/* aixemu: XCOFF loader -- maps an AIX program and the shared objects it
 * imports (archive members such as libc.a(shr_64.o)), applies loader-section
 * relocations, and binds imports: from other modules by name, from the
 * kernel (/unix) through kernel.c. Both widths are supported: XCOFF64 (magic
 * 0x01F7) and XCOFF32 (magic 0x01DF); the width-dependent field layouts are
 * measured and documented at parse().
 *
 * Format: IBM AIX Files Reference, "XCOFF Object File Format" and "ar File
 * Format (Big)" (public documentation). */
#include "sys.h"

#define STYP_TEXT 0x20
#define STYP_DATA 0x40
#define STYP_BSS 0x80
#define STYP_LOADER 0x1000
#define L_EXPORT 0x10
#define L_IMPORT 0x40

const char *const *lib_search;

struct sym {
	const char *name;
	u64 value;
	i16 scnum;
	u8 type, cls;
	i32 ifile;
	u8 resolving, resolved;
	u64 addr; /* resolved address (imports) */
};

struct module {
	char *spec;
	u8 *img;
	u64 size;
	int nscns;
	u8 *scnhdr;
	u8 width32;		/* 1 when this module is XCOFF32 (magic 0x01DF) */
	u64 text_vaddr, text_size, text_off;
	u64 data_vaddr, data_size, data_off, bss_end;
	u64 tdelta, ddelta;
	u64 entry_desc;
	int nimp;
	char **imp_path, **imp_base, **imp_mem;
	struct module **imp_mod; /* per import id; NULL for /unix or deferred */
	int nsyms;
	struct sym *syms;
	u32 nreloc;
	u8 *rel;
	struct module *next;
};

static struct module *modules;
static struct module *exe; /* the program image (load_module ... is_exe) */

static u16 be16(const u8 *p) { return (u16)(p[0] << 8 | p[1]); }
static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static u64 be64(const u8 *p) { return (u64)be32(p) << 32 | be32(p + 4); }

static char *xstrdup(const char *s)
{
	size_t n = strlen(s) + 1;
	char *d = xalloc(n);
	memcpy(d, s, n);
	return d;
}

static u64 decnum(const u8 *p, int n)
{
	u64 v = 0;
	for (int i = 0; i < n && p[i] >= '0' && p[i] <= '9'; i++)
		v = v * 10 + (p[i] - '0');
	return v;
}

/* Find a member of a big-format archive (<bigaf>). */
static u8 *archive_member(u8 *ar, u64 arsize, const char *member, u64 *size)
{
	if (arsize < 128 || memcmp(ar, "<bigaf>\n", 8))
		return NULL;
	u64 off = decnum(ar + 68, 20), last = decnum(ar + 88, 20);
	while (off && off + 112 < arsize) {
		u8 *h = ar + off;
		u64 msize = decnum(h, 20), next = decnum(h + 20, 20);
		u64 namlen = decnum(h + 108, 4);
		if (namlen == strlen(member) && !memcmp(h + 112, member, namlen)) {
			*size = msize;
			return h + 112 + namlen + (namlen & 1) + 2;
		}
		if (off == last)
			break;
		off = next;
	}
	return NULL;
}

static u8 *find_file(const char *path, const char *base, u64 *size, char *found, size_t n)
{
	u8 *img;
	for (const char *const *d = lib_search; d && *d; d++) {
		snprintf_s(found, n, "%s/%s", *d, base);
		if ((img = read_file(found, size)))
			return img;
	}
	/* then the import's own path list (colon separated) */
	for (const char *p = path; p && *p;) {
		const char *c = strchr(p, ':');
		size_t l = c ? (size_t)(c - p) : strlen(p);
		if (l < n - strlen(base) - 2) {
			memcpy(found, p, l);
			found[l] = '/';
			memcpy(found + l + 1, base, strlen(base) + 1);
			if ((img = read_file(found, size)))
				return img;
		}
		p = c ? c + 1 : NULL;
	}
	if (strchr(base, '/') && (img = read_file(base, size))) {
		snprintf_s(found, n, "%s", base);
		return img;
	}
	return NULL;
}

static u64 sdelta(struct module *m, int scnum)
{
	if (scnum <= 0 || scnum > m->nscns)
		return 0;
	/* Scnhdr: 72 B (flags @ +64) for XCOFF64, 40 B (flags @ +36) for XCOFF32 */
	u32 flags = be32(m->scnhdr + (m->width32 ? 40 : 72) * (scnum - 1) + (m->width32 ? 36 : 64)) & 0xffff;
	return flags == STYP_TEXT ? m->tdelta : m->ddelta;
}

/* Parse the file header, section headers, loader section (symbol table, string
 * tables, import ids) and relocation table of an XCOFF module. XCOFF64 (magic
 * 0x01F7) and XCOFF32 (magic 0x01DF) share the structure but differ in widths
 * and field layout; every width-dependent read is measured (M5 survey Area 3,
 * cross-checked against tools/xcoffdump.py and the project's binutils):
 *
 *              XCOFF64                  XCOFF32
 *   filehdr    24 B                     20 B
 *   Scnhdr     72 B; vaddr/size/off     40 B; vaddr/size/off be32
 *              be64 @16/24/32; flags    be32 @12/16/20; flags
 *              @64                      @36
 *   loader hdr 10 fields; impoff/stoff/ 8 x be32 (ver, nsyms, nreloc, istlen,
 *              symoff/rldoff be64       nimpid, impoff, stlen, stoff);
 *              @24/32/40/48; symoff     symoff = 32; NO rldoff -- the reloc
 *              observed = 56            table sits after the symtab
 *   sym entry  24 B; value be64 @0;     24 B; name inline (8 B @0) or, when
 *              name = strtab off be32   the first 4 bytes are zero, a be32
 *              @8; value/scnum/type/    strtab offset @4; value be32 @8;
 *              cls/ifile @12..19        scnum/type/cls/ifile @12..19
 *   reloc      16 B; vaddr be64 @0;     12 B; vaddr be32 @0; symndx be32 @4;
 *              r_type be16 @8; secnum   r_type be16 @8; secnum be16 @10
 *              @10; symnum be32 @12     (r_type = type | rsize << 8)
 *   entry      opthdr entry[8] @80      opthdr entry[4] @16 (E1-gated)
 */
static void parse(struct module *m)
{
	u8 *f = m->img;
	u16 magic = be16(f);
	if (magic != 0x01F7 && magic != 0x01DF)
		die("%s: not an XCOFF module (magic %x)", m->spec, magic);
	m->width32 = magic == 0x01DF;
	m->nscns = be16(f + 2);
	u16 opthdr = be16(f + 16);
	int fhlen = m->width32 ? 20 : 24;	/* filehdr: 20 B (32-bit), 24 B (64-bit) */
	int scnlen = m->width32 ? 40 : 72;	/* Scnhdr:  40 B (32-bit), 72 B (64-bit) */
	m->scnhdr = f + fhlen + opthdr;
	u8 *ldr = NULL;
	for (int i = 0; i < m->nscns; i++) {
		u8 *s = m->scnhdr + scnlen * i;
		u32 flags = be32(s + (m->width32 ? 36 : 64)) & 0xffff;
		u64 vaddr, size, off;
		if (m->width32) {
			vaddr = be32(s + 12);
			size = be32(s + 16);
			off = be32(s + 20);
		} else {
			vaddr = be64(s + 16);
			size = be64(s + 24);
			off = be64(s + 32);
		}
		if (flags == STYP_TEXT)
			m->text_vaddr = vaddr, m->text_size = size, m->text_off = off;
		else if (flags == STYP_DATA)
			m->data_vaddr = vaddr, m->data_size = size, m->data_off = off;
		else if (flags == STYP_BSS)
			m->bss_end = vaddr + size;
		else if (flags == STYP_LOADER)
			ldr = f + off;
	}
	if (!m->bss_end)
		m->bss_end = m->data_vaddr + m->data_size;
	/* Entry point, from the optional header, gated by the E1 flag (f_flags bit
	 * 0x0002): XCOFF64 entry[8] @ +80 (needs opthdr >= 0x58); XCOFF32 entry[4]
	 * @ +16 (needs opthdr >= 20). Both are data-segment vaddrs; module_entry()
	 * adds ddelta. */
	if (m->width32) {
		if (opthdr >= 20 && (be16(f + 18) & 0x0002))
			m->entry_desc = be32(f + fhlen + 16);
	} else if (opthdr >= 0x58 && (be16(f + 18) & 0x0002))
		m->entry_desc = be64(f + fhlen + 80);
	if (!ldr)
		die("%s: no loader section", m->spec);

	m->nsyms = be32(ldr + 4);
	m->nreloc = be32(ldr + 8);
	m->nimp = be32(ldr + 16);
	u64 impoff, stoff, symoff, rldoff;
	if (m->width32) {
		/* XCOFF32 loader header: 8 x be32; the symbol table follows the
		 * header (symoff = 32) and the relocation table follows the symbol
		 * table (there is no rldoff field). */
		impoff = be32(ldr + 20);
		stoff = be32(ldr + 28);
		symoff = 32;
		rldoff = symoff + 24 * m->nsyms;
	} else {
		impoff = be64(ldr + 24);
		stoff = be64(ldr + 32);
		symoff = be64(ldr + 40);
		rldoff = be64(ldr + 48);
	}
	m->imp_path = xalloc(sizeof(char *) * m->nimp);
	m->imp_base = xalloc(sizeof(char *) * m->nimp);
	m->imp_mem = xalloc(sizeof(char *) * m->nimp);
	m->imp_mod = xalloc(sizeof(void *) * m->nimp);
	char *p = (char *)ldr + impoff;
	for (int i = 0; i < m->nimp; i++) {
		m->imp_path[i] = p, p += strlen(p) + 1;
		m->imp_base[i] = p, p += strlen(p) + 1;
		m->imp_mem[i] = p, p += strlen(p) + 1;
		m->imp_mod[i] = NULL;
	}
	m->syms = xalloc(sizeof(struct sym) * (m->nsyms ? m->nsyms : 1));
	memset(m->syms, 0, sizeof(struct sym) * (m->nsyms ? m->nsyms : 1));
	for (int i = 0; i < m->nsyms; i++) {
		u8 *s = ldr + symoff + 24 * i;
		struct sym *y = &m->syms[i];
		if (m->width32) {
			/* XCOFF32 sym entry: name inline (8 B) or, when the first
			 * 4 bytes are zero, a be32 string-table offset @ +4; value
			 * be32 @ +8. An 8-character inline name has no NUL in its
			 * field, so copy it NUL-terminated (matches xcoffdump's
			 * rstrip); shorter names are NUL-padded and can be pointed
			 * at directly. */
			if (s[0] | s[1] | s[2] | s[3]) {
				if (s[7]) {
					char *nb = xalloc(9);
					memcpy(nb, s, 8);
					nb[8] = 0;
					y->name = nb;
				} else
					y->name = (char *)s;
			} else
				y->name = (char *)ldr + stoff + be32(s + 4);
			y->value = be32(s + 8);
		} else {
			y->value = be64(s);
			y->name = (char *)ldr + stoff + be32(s + 8);
		}
		y->scnum = (i16)be16(s + 12);
		y->type = s[14];
		y->cls = s[15];
		y->ifile = (i32)be32(s + 16);
	}
	m->rel = ldr + rldoff;
}

static void map_module(struct module *m, int is_exe)
{
	u64 tpage = m->text_vaddr & 0xfff, dpage = m->data_vaddr & 0xfff;
	u64 tlen = (tpage + m->text_size + 0xffff) & ~0xffffUL;
	u64 dlen = (dpage + (m->bss_end - m->data_vaddr) + 0xffff) & ~0xffffUL;
	u8 *t, *d;
	if (is_exe) {
		t = map_anon(m->text_vaddr - tpage, tlen, PROT_READ | PROT_WRITE | PROT_EXEC) + tpage;
		d = map_anon(m->data_vaddr - dpage, dlen, PROT_READ | PROT_WRITE | PROT_EXEC) + dpage;
	} else {
		t = (u8 *)map_anon(0, tlen, PROT_READ | PROT_WRITE | PROT_EXEC) + tpage;
		d = (u8 *)map_anon(0, dlen, PROT_READ | PROT_WRITE) + dpage;
	}
	memcpy(t, m->img + m->text_off, m->text_size);
	memcpy(d, m->img + m->data_off, m->data_size);
	m->tdelta = (u64)t - m->text_vaddr;
	m->ddelta = (u64)d - m->data_vaddr;
	if (trace)
		eprintf("[load] %s: text %lx+%lx data %lx+%lx\n", m->spec, (u64)t, m->text_size, (u64)d,
			m->bss_end - m->data_vaddr);
}

static u64 resolve(struct module *m, struct sym *y);

static struct sym *find_export(struct module *m, const char *name)
{
	for (int i = 0; i < m->nsyms; i++)
		if ((m->syms[i].type & L_EXPORT) && !strcmp(m->syms[i].name, name))
			return &m->syms[i];
	return NULL;
}

static u64 export_addr(struct module *m, struct sym *y)
{
	if (y->type & L_IMPORT) /* re-exported import */
		return resolve(m, y);
	return y->value + sdelta(m, y->scnum);
}

static int unresolved_count;

static u64 resolve(struct module *m, struct sym *y)
{
	if (y->resolved)
		return y->addr;
	if (y->resolving)
		die("%s: import cycle on %s", m->spec, y->name);
	y->resolving = 1;
	u64 a = 0;
	int f = y->ifile;
	if (f > 0 && f < m->nimp && !strcmp(m->imp_base[f], "unix") && !m->imp_mem[f][0]) {
		a = kernel_resolve(y->name, y->cls, y->value);
	} else if (f > 0 && f < m->nimp && m->imp_mod[f]) {
		struct sym *e = find_export(m->imp_mod[f], y->name);
		if (e)
			a = export_addr(m->imp_mod[f], e);
		else {
			eprintf("aixemu: %s: %s not exported by %s\n", m->spec, y->name, m->imp_mod[f]->spec);
			unresolved_count++;
		}
	} else {
		/* deferred / runtime import: search every loaded module */
		for (struct module *o = modules; o && !a; o = o->next) {
			struct sym *e = o != m ? find_export(o, y->name) : NULL;
			if (e)
				a = export_addr(o, e);
		}
		if (!a && trace)
			eprintf("[load] %s: deferred import %s unresolved\n", m->spec, y->name);
	}
	y->addr = a;
	y->resolved = 1;
	y->resolving = 0;
	return a;
}

/* Apply the loader-section relocations. XCOFF64 entries are 16 B (vaddr be64
 * @0, r_type be16 @8, secnum @10, symnum be32 @12); XCOFF32 ldrel entries are
 * 12 B (vaddr be32 @0, symndx be32 @4, r_type be16 @8, rsecnm be16 @10), where
 * r_type = type | (rsize << 8) and the field width is (rsize & 0x1f) + 1 bits
 * (0x3f for 64-bit). The symndx convention is shared: 0 -> text delta, 1/2 ->
 * data delta, >= 3 -> symbol (symndx - 3).
 *
 * Applied types: R_POS/R_RL/R_RLA (add), R_NEG (subtract), and -- XCOFF32 only
 * -- R_REF, which is a non-relocating reference (it stops the AIX linker's GC
 * from dropping a csect) and has no field to update. The survey measured the
 * loader relocations of real 32-bit modules (libc.a shr.o: 16439, a linked
 * executable: 2) as entirely R_POS; R_TOC/R_RBR_26 and the other XCOFF32 types
 * occur as *section* relocations, which ld resolves at link time and which
 * therefore never reach the loader. Applying them at load time would need a TOC
 * model / branch patching this loader does not have (the 64-bit loader has none
 * either), so they are decoded by the parse path but reported here rather than
 * applied -- a loud signal, not a silently wrong image. */
static void relocate(struct module *m)
{
	for (u32 i = 0; i < m->nreloc; i++) {
		u64 vaddr, v, where;
		u16 rt;
		i16 secnm;
		u32 symndx;
		u8 type, bits;
		if (m->width32) {
			u8 *r = m->rel + 12 * i;
			vaddr = be32(r);
			symndx = be32(r + 4);
			rt = be16(r + 8);
			secnm = (i16)be16(r + 10);
		} else {
			u8 *r = m->rel + 16 * i;
			vaddr = be64(r);
			rt = be16(r + 8);
			secnm = (i16)be16(r + 10);
			symndx = be32(r + 12);
		}
		type = rt & 0xff;
		bits = m->width32 ? ((rt >> 8 & 0x1f) + 1) : ((rt >> 8 & 0x3f) + 1);
		if (m->width32 && type == 0x0f) /* R_REF: non-relocating reference */
			continue;
		where = vaddr + sdelta(m, secnm);
		if (symndx < 3)
			v = symndx == 0 ? m->tdelta : m->ddelta;
		else {
			struct sym *y = &m->syms[symndx - 3];
			v = (y->type & L_IMPORT) ? resolve(m, y) : sdelta(m, y->scnum);
		}
		if (type == 0x01) /* R_NEG */
			v = -v;
		else if (type != 0x00 && type != 0x0c && type != 0x0d) /* R_POS, R_RL, R_RLA */
			die("%s: unsupported loader relocation type %x", m->spec, type);
		if (bits == 64)
			*(u64 *)where += v;
		else if (bits == 32)
			*(u32 *)where += (u32)v;
		else if (m->width32 && bits == 16)
			*(u16 *)where += (u16)v;
		else
			die("%s: unsupported relocation size %d", m->spec, bits);
	}
}

/* Set while the executable and its dependency tree load: any missing
 * module then is fatal, as before runtime load() existed. */
static int loading_exe;

/* Drop a module whose load failed from the cache, so a later load() can
 * retry once the missing dependency exists. Its mapping is leaked. */
static void forget_module(struct module *m)
{
	for (struct module **p = &modules; *p; p = &(*p)->next)
		if (*p == m) {
			*p = m->next;
			return;
		}
}

struct module *load_module(const char *spec, int is_exe)
{
	if (is_exe)
		loading_exe = 1;
	for (struct module *m = modules; m; m = m->next)
		if (!strcmp(m->spec, spec))
			return m;
	struct module *m = xalloc(sizeof *m);
	memset(m, 0, sizeof *m);
	m->spec = xstrdup(spec);

	/* "base(member)" or a path */
	char base[512], member[256] = "";
	snprintf_s(base, sizeof base, "%s", spec);
	char *lp = strchr(base, '(');
	if (lp && base[strlen(base) - 1] == ')') {
		*lp = 0;
		snprintf_s(member, sizeof member, "%s", lp + 1);
		member[strlen(member) - 1] = 0;
	}
	char found[1024];
	u64 size;
	u8 *img = is_exe ? read_file(spec, &size) : find_file(NULL, base, &size, found, sizeof found);
	if (!img) {
		/* Load-time (exe) failure is fatal; a runtime load of a missing
		 * module is an error the caller handles (returns -1/ENOENT). */
		if (loading_exe)
			die("cannot find %s (searched --lib directories)", is_exe ? spec : base);
		return NULL;
	}
	if (member[0]) {
		img = archive_member(img, size, member, &size);
		if (!img) {
			if (loading_exe)
				die("%s: no member %s", base, member);
			return NULL;
		}
	}
	m->img = img;
	m->size = size;
	parse(m);
	map_module(m, is_exe);
	m->next = modules; /* register before dependencies (cycles) */
	modules = m;
	if (is_exe)
		exe = m;

	for (int i = 1; i < m->nimp; i++) {
		const char *b = m->imp_base[i];
		if (!b[0] || !strcmp(b, ".") || !strcmp(b, "..") || (!strcmp(b, "unix") && !m->imp_mem[i][0]))
			continue;
		char dep[600];
		if (m->imp_mem[i][0])
			snprintf_s(dep, sizeof dep, "%s(%s)", b, m->imp_mem[i]);
		else
			snprintf_s(dep, sizeof dep, "%s", b);
		m->imp_mod[i] = load_module(dep, 0);
		if (!m->imp_mod[i]) {
			/* A runtime load fails as a whole when a dependency is
			 * missing (load() reports it), rather than binding the
			 * dependency's imports to zero. */
			forget_module(m);
			return NULL;
		}
	}
	relocate(m);
	if (unresolved_count && is_exe)
		eprintf("aixemu: %d unresolved imports (calls to them will fault)\n", unresolved_count);
	if (is_exe)
		loading_exe = 0;
	return m;
}

u64 module_entry(struct module *m)
{
	return m->entry_desc + m->ddelta;
}

/* The program image (the module loaded with is_exe): kernel.c's exec
 * initialisation reads the __rtinit table from it (docs/abi/aixemu.md). */
struct module *module_exe(void)
{
	return exe;
}

/* Runtime address of a data symbol the module defines, or 0 when it does
 * not. Imports (L_IMPORT) are not returned: callers want definitions. */
u64 module_symbol_addr(struct module *m, const char *name)
{
	for (int i = 0; i < m->nsyms; i++)
		if (!(m->syms[i].type & L_IMPORT) && !strcmp(m->syms[i].name, name))
			return m->syms[i].value + sdelta(m, m->syms[i].scnum);
	return 0;
}

void module_where(u64 a, char *buf, size_t n)
{
	for (struct module *m = modules; m; m = m->next) {
		u64 t = m->text_vaddr + m->tdelta, d = m->data_vaddr + m->ddelta;
		if (a >= t && a < t + m->text_size) {
			snprintf_s(buf, n, "%s text+%lx", m->spec, a - t + m->text_vaddr);
			return;
		}
		if (a >= d && a < d + (m->bss_end - m->data_vaddr)) {
			snprintf_s(buf, n, "%s data+%lx", m->spec, a - d + m->data_vaddr);
			return;
		}
	}
	snprintf_s(buf, n, "?");
}

u64 module_data_end(struct module *m)
{
	return m->bss_end + m->ddelta;
}

/* The module's data base: the relocated start of its data section. This is
 * what the loader-block load callback (+0) returns to the caller (the M2-
 * observed load contract: the data base, idempotent, errno untouched). */
u64 module_data_base(struct module *m)
{
	return m->data_vaddr + m->ddelta;
}
