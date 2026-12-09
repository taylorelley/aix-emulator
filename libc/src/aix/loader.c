/* aixlibc: the mini-loader core (docs/abi/aixlibc.md § Loader interface,
 * Ruling). aixlibc loads XCOFF modules itself -- open the file, extract
 * the archive member, map it, apply loader-section relocations, build
 * the symbol table, run the module's __rtinit init entries. The system
 * loader's entries are not used: both routes were rejected by probe
 * evidence (loader region read-only, r2-writing prologues; /unix kload
 * poisons the process).
 *
 * Format model: aixemu/xcoff.c (our own code, same format) -- parse,
 * archive_member, relocate, find_export, load_module. Facts: the XCOFF64
 * and <bigaf> archive layouts (public IBM documentation, as recorded in
 * aixemu/xcoff.c), the __rtinit table layout (measured from our own
 * toolchain's linker output, 2026-12-09: a data symbol __rtinit whose
 * value is the table; u32 +8 = offset of the init descriptor slot,
 * +12 = fini; each slot holds the relocated address of a function
 * descriptor {entry, TOC, env}), and the kernel-call contracts
 * (docs/abi/aixemu.md, docs/abi/aixlibc.md).
 *
 * One implementation for both platforms: everything goes through the
 * kernel-call boundary (kernel.h); no platform forks.
 *
 * Limits (v1, documented):
 *  - /unix imports of a loaded module are left unresolved: guest code
 *    has no /unix symbol table (the program's own modules get their
 *    kernel imports bound by the platform loader at exec).
 *  - Not thread-safe: one loader call at a time (the public API layer
 *    decides whether to serialise).
 *  - A dependency that fails to load leaves its imports unresolved
 *    (0); the open itself still succeeds (deferred-import behaviour,
 *    as in aixemu). Deferred imports resolve within the open's module
 *    tree, not process-wide.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel.h"
#include "loader.h"

/* ---- XCOFF / archive constants (as in aixemu/xcoff.c) ---- */
#define XCOFF_MAGIC64 0x01F7
#define STYP_TEXT   0x20
#define STYP_DATA   0x40
#define STYP_BSS    0x80
#define STYP_LOADER 0x1000
#define L_EXPORT 0x10
#define L_IMPORT 0x40

#define R_POS 0x00
#define R_NEG 0x01
#define R_RL  0x0c
#define R_RLA 0x0d

/* Kernel-call constants (docs/abi/aixlibc.md, sysroot headers). */
#define K_OPEN_RDONLY 0        /* O_RDONLY (AIX fcntl.h) */
#define K_SEEK_END 2           /* SEEK_END */
#define K_PROT_READ  1
#define K_PROT_WRITE 2
#define K_PROT_EXEC  4
#define K_MAP_PRIVATE 2
#define K_MAP_ANON    0x10
#define K_PAGE 4096UL

#define LMOD_MAX   64   /* handle table size; handles are 1..LMOD_MAX */
#define LMOD_DEPTH 8    /* dependency recursion bound */

struct lsym {
	const char *name;
	unsigned long value;
	short scnum;
	unsigned char type, cls;
	int ifile;
	unsigned char resolving, resolved;
	unsigned long addr;   /* resolved address (imports) */
};

struct lmod {
	long handle;          /* registry slot + 1 */
	struct lmod *tree;    /* head of this open's module list (close frees it) */
	struct lmod *next;    /* next module of this open's list */
	int broken;           /* loaded but relocation failed: not a dep */
	char *spec;           /* the spec this module was loaded for */
	char *file;           /* the file name (ld_info filename) */
	char *member;         /* archive member name, or NULL */
	unsigned char *img;   /* mapped file image, at the member (or file) */
	unsigned char *img_base; /* base of the mapping (for munmap) */
	unsigned long img_len;   /* mapped length */
	unsigned long img_size;  /* member (or file) size */
	int nscns;
	unsigned char *scnhdr;
	unsigned long text_vaddr, text_size, text_off;
	unsigned long data_vaddr, data_size, data_off, bss_end;
	unsigned long tdelta, ddelta;
	unsigned char *text, *data;        /* mapped sections */
	unsigned char *text_base, *data_base; /* mapping bases */
	unsigned long text_len, data_len;
	int nsyms;
	struct lsym *syms;
	unsigned int nreloc;
	unsigned char *rel;
	int nimp;
	char **imp_base, **imp_mem;
	struct lmod **deps;   /* per import id; NULL for /unix or failed */
};

/* The handle table: small-integer handles (slot + 1). A closed slot may
 * be reused *(assumed)* -- the oracle pins only "new handle per call"
 * and EINVAL for bogus handles. */
static struct lmod *registry[LMOD_MAX];

static struct lmod *slot_get(long handle)
{
	return handle > 0 && handle <= LMOD_MAX ? registry[handle - 1] : 0;
}

static long slot_alloc(void)
{
	for (int i = 0; i < LMOD_MAX; i++)
		if (!registry[i])
			return i + 1;
	return 0;
}

/* ---- big-endian readers (XCOFF is big-endian) ---- */
static unsigned short be16(const unsigned char *p)
{
	return (unsigned short)(p[0] << 8 | p[1]);
}
static unsigned int be32(const unsigned char *p)
{
	return (unsigned int)p[0] << 24 | (unsigned int)p[1] << 16 |
	       (unsigned int)p[2] << 8 | p[3];
}
static unsigned long be64(const unsigned char *p)
{
	return (unsigned long)be32(p) << 32 | be32(p + 4);
}

/* <bigaf> decimal field (aixemu/xcoff.c decnum). */
static unsigned long decnum(const unsigned char *p, int n)
{
	unsigned long v = 0;
	for (int i = 0; i < n && p[i] >= '0' && p[i] <= '9'; i++)
		v = v * 10 + (p[i] - '0');
	return v;
}

static void *xmalloc(size_t n)
{
	void *p = malloc(n);
	if (!p)
		abort();
	return p;
}

static char *xstrdup(const char *s)
{
	size_t n = strlen(s) + 1;
	char *d = xmalloc(n);
	memcpy(d, s, n);
	return d;
}

/* ---- file access: map the whole file, find the member inside ---- */

/* Map path read-private. Returns the mapping base; *size gets the file
 * size. Failures set errno: ENOENT passes through from kopen; anything
 * else in the read path becomes EACCES (the oracle: a non-archive or
 * unreadable path is EACCES; kloader-dl observed dlopen("/tmp")=13). */
static unsigned char *map_file(const char *path, unsigned long *size)
{
	int fd = __k_kopen(path, K_OPEN_RDONLY, 0);
	if (fd < 0) {
		if (!errno)
			errno = EACCES;
		return 0;
	}
	unsigned long sz;
	if (__k_klseek(fd, 0, K_SEEK_END, (long *)&sz) < 0 || !sz) {
		/* unreadable (e.g. a directory): the oracle's non-archive
		 * answer is EACCES whatever the kernel said */
		errno = EACCES;
		__k_close(fd);
		return 0;
	}
	unsigned long len = (sz + K_PAGE - 1) & ~(K_PAGE - 1);
	void *p = __k_mmap(0, len, K_PROT_READ, K_MAP_PRIVATE, fd, 0);
	__k_close(fd);
	if (!p || p == (void *)-1) {
		if (!errno)
			errno = EACCES;
		return 0;
	}
	*size = sz;
	return p;
}

/* Find a member of a big-format archive (<bigaf>) inside the mapped
 * image. Returns the member data, or 0 with errno set: EACCES (not a
 * big archive), ENOENT (no such member), EINVAL (member out of range). */
static unsigned char *archive_member(unsigned char *ar, unsigned long arsize,
				     const char *member, unsigned long *size)
{
	if (arsize < 128 || memcmp(ar, "<bigaf>\n", 8)) {
		errno = EACCES;
		return 0;
	}
	unsigned long off = decnum(ar + 68, 20), last = decnum(ar + 88, 20);
	while (off && off + 112 < arsize) {
		unsigned char *h = ar + off;
		unsigned long msize = decnum(h, 20), next = decnum(h + 20, 20);
		unsigned long namlen = decnum(h + 108, 4);
		if (namlen == strlen(member) && !memcmp(h + 112, member, namlen)) {
			unsigned long data = off + 112 + namlen + (namlen & 1) + 2;
			if (data + msize > arsize) {
				errno = EINVAL;
				return 0;
			}
			*size = msize;
			return ar + data;
		}
		if (off == last)
			break;
		off = next;
	}
	errno = ENOENT;
	return 0;
}

/* ---- module parse (model: aixemu/xcoff.c parse) ---- */

static unsigned long sdelta(struct lmod *m, int scnum)
{
	if (scnum <= 0 || scnum > m->nscns)
		return 0;
	unsigned int flags = be32(m->scnhdr + 72 * (scnum - 1) + 64) & 0xffff;
	return flags == STYP_TEXT ? m->tdelta : m->ddelta;
}

static int parse(struct lmod *m)
{
	unsigned char *f = m->img;
	if (m->img_size < 24 || be16(f) != XCOFF_MAGIC64) {
		errno = EACCES;   /* bad magic: not a 64-bit XCOFF module */
		return -1;
	}
	m->nscns = be16(f + 2);
	unsigned int opthdr = be16(f + 16);
	if (m->img_size < 24 + opthdr + 72UL * m->nscns) {
		errno = EINVAL;
		return -1;
	}
	m->scnhdr = f + 24 + opthdr;
	unsigned char *ldr = 0;
	for (int i = 0; i < m->nscns; i++) {
		unsigned char *s = m->scnhdr + 72 * i;
		unsigned int flags = be32(s + 64) & 0xffff;
		unsigned long vaddr = be64(s + 16), size = be64(s + 24),
			      off = be64(s + 32);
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
	if (!m->text_size || !m->data_vaddr || !ldr || m->bss_end < m->data_vaddr) {
		errno = EINVAL;   /* structurally broken module */
		return -1;
	}
	if (m->text_off + m->text_size > m->img_size ||
	    m->data_off + m->data_size > m->img_size ||
	    (unsigned long)(ldr - f) + 56 > m->img_size) {
		errno = EINVAL;
		return -1;
	}

	m->nsyms = be32(ldr + 4);
	m->nreloc = be32(ldr + 8);
	m->nimp = be32(ldr + 16);
	unsigned long impoff = be64(ldr + 24), stoff = be64(ldr + 32),
		      symoff = be64(ldr + 40), rldoff = be64(ldr + 48);
	if ((unsigned long)(ldr + impoff - f) + 1 > m->img_size ||
	    (unsigned long)(ldr + stoff - f) + 1 > m->img_size ||
	    (unsigned long)(ldr + symoff - f) + 24UL * m->nsyms > m->img_size ||
	    (unsigned long)(ldr + rldoff - f) + 16UL * m->nreloc > m->img_size) {
		errno = EINVAL;
		return -1;
	}
	if ((unsigned long)m->nimp > m->img_size) {
		errno = EINVAL;   /* each import needs at least its NULs */
		return -1;
	}
	m->imp_base = xmalloc(sizeof(char *) * (m->nimp ? m->nimp : 1));
	m->imp_mem = xmalloc(sizeof(char *) * (m->nimp ? m->nimp : 1));
	m->deps = xmalloc(sizeof(struct lmod *) * (m->nimp ? m->nimp : 1));
	char *p = (char *)ldr + impoff;
	for (int i = 0; i < m->nimp; i++) {
		for (int j = 0; j < 3; j++) {   /* path list, base, member */
			/* bound the walk: a broken module must not run p past
			 * the mapping (the page-rounded file mapping zero-fills
			 * to its end, so a NUL is found before it) */
			if ((unsigned char *)p >= m->img_base + m->img_len) {
				errno = EINVAL;
				return -1;
			}
			if (j == 1)
				m->imp_base[i] = p;
			else if (j == 2)
				m->imp_mem[i] = p;
			p += strlen(p) + 1;
		}
	}
	m->syms = xmalloc(sizeof(struct lsym) * (m->nsyms ? m->nsyms : 1));
	memset(m->syms, 0, sizeof(struct lsym) * (m->nsyms ? m->nsyms : 1));
	for (int i = 0; i < m->nsyms; i++) {
		unsigned char *s = ldr + symoff + 24 * i;
		struct lsym *y = &m->syms[i];
		y->value = be64(s);
		y->name = (char *)ldr + stoff + be32(s + 8);
		y->scnum = (short)be16(s + 12);
		y->type = s[14];
		y->cls = s[15];
		y->ifile = (int)be32(s + 16);
	}
	m->rel = ldr + rldoff;
	return 0;
}

/* ---- mapping (model: aixemu/xcoff.c map_module, shared-object side) ---- */

static int map_sections(struct lmod *m)
{
	unsigned long tpage = m->text_vaddr & (K_PAGE - 1);
	unsigned long tlen = (tpage + m->text_size + K_PAGE - 1) & ~(K_PAGE - 1);
	unsigned long dpage = m->data_vaddr & (K_PAGE - 1);
	unsigned long dlen = (dpage + (m->bss_end - m->data_vaddr) + K_PAGE - 1)
			     & ~(K_PAGE - 1);
	void *t = __k_mmap(0, tlen, K_PROT_READ | K_PROT_WRITE | K_PROT_EXEC,
			   K_MAP_PRIVATE | K_MAP_ANON, -1, 0);
	if (!t || t == (void *)-1)
		return -1;   /* errno from the kernel */
	void *d = __k_mmap(0, dlen, K_PROT_READ | K_PROT_WRITE,
			   K_MAP_PRIVATE | K_MAP_ANON, -1, 0);
	if (!d || d == (void *)-1) {
		__k_munmap(t, tlen);
		return -1;
	}
	memcpy((char *)t + tpage, m->img + m->text_off, m->text_size);
	memcpy((char *)d + dpage, m->img + m->data_off, m->data_size);
	m->text_base = t;
	m->data_base = d;
	m->text = (unsigned char *)t + tpage;
	m->data = (unsigned char *)d + dpage;
	m->text_len = tlen;
	m->data_len = dlen;
	m->tdelta = (unsigned long)m->text - m->text_vaddr;
	m->ddelta = (unsigned long)m->data - m->data_vaddr;
	return 0;
}

/* ---- symbols ---- */

static struct lsym *find_export(struct lmod *m, const char *name)
{
	for (int i = 0; i < m->nsyms; i++)
		if ((m->syms[i].type & L_EXPORT) && !strcmp(m->syms[i].name, name))
			return &m->syms[i];
	return 0;
}

static unsigned long resolve(struct lmod *m, struct lsym *y, int depth);

static unsigned long export_addr(struct lmod *m, struct lsym *y, int depth)
{
	if (y->type & L_IMPORT)   /* re-exported import */
		return resolve(m, y, depth);
	return y->value + sdelta(m, y->scnum);
}

/* Search m and its dependency tree (bounded) for an export; *owner
 * receives the module that exports it. */
static struct lsym *find_export_in(struct lmod *m, const char *name, int depth,
				   struct lmod **owner)
{
	if (!m || depth > LMOD_DEPTH)
		return 0;
	struct lsym *y = find_export(m, name);
	if (y) {
		*owner = m;
		return y;
	}
	for (int i = 0; i < m->nimp; i++)
		if (m->deps[i]) {
			y = find_export_in(m->deps[i], name, depth + 1, owner);
			if (y)
				return y;
		}
	return 0;
}

/* Resolve an import: from its import file's module, else deferred
 * (search the open's tree -- the aixemu model). /unix imports stay
 * unresolved in v1 (no guest-side /unix symbol table; file header). */
static unsigned long resolve(struct lmod *m, struct lsym *y, int depth)
{
	if (y->resolved)
		return y->addr;
	if (y->resolving || depth > LMOD_DEPTH)
		return 0;   /* cycle or depth: give up (aixemu dies; we don't) */
	y->resolving = 1;
	unsigned long a = 0;
	int f = y->ifile;
	if (f > 0 && f < m->nimp && !strcmp(m->imp_base[f], "unix") &&
	    !m->imp_mem[f][0]) {
		/* kernel import: unresolved in v1 */
	} else if (f > 0 && f < m->nimp && m->deps[f]) {
		struct lsym *e = find_export(m->deps[f], y->name);
		if (e)
			a = export_addr(m->deps[f], e, depth + 1);
	}
	if (!a) {
		struct lmod *owner = 0;
		struct lsym *e = find_export_in(m, y->name, 0, &owner);
		if (e)
			a = export_addr(owner, e, depth);
	}
	y->addr = a;
	y->resolved = 1;
	y->resolving = 0;
	return a;
}

/* ---- loader relocations (model: aixemu/xcoff.c relocate) ---- */

static int relocate_mod(struct lmod *m, int depth)
{
	for (unsigned int i = 0; i < m->nreloc; i++) {
		unsigned char *r = m->rel + 16 * i;
		unsigned long vaddr = be64(r);
		unsigned short rt = be16(r + 8);
		short secnm = (short)be16(r + 10);
		unsigned int symndx = be32(r + 12);
		unsigned char type = rt & 0xff, bits = (rt >> 8 & 0x3f) + 1;
		unsigned char *where = (unsigned char *)vaddr + sdelta(m, secnm);
		unsigned long v;
		/* bound the target: a broken relocation must not write wild
		 * (every legitimate target is in the module's text or data
		 * mapping; bound at the mapping ends, not the section starts) */
		if (where < m->text_base || where >= m->text_base + m->text_len)
			if (where < m->data_base || where >= m->data_base + m->data_len) {
				errno = EINVAL;
				return -1;
			}
		if (symndx < 3)
			v = symndx == 0 ? m->tdelta : m->ddelta;
		else {
			if (symndx - 3 >= (unsigned)m->nsyms) {
				errno = EINVAL;
				return -1;
			}
			struct lsym *y = &m->syms[symndx - 3];
			v = (y->type & L_IMPORT) ? resolve(m, y, depth)
				: sdelta(m, y->scnum);
		}
		if (type == R_NEG)
			v = -v;
		else if (type != R_POS && type != R_RL && type != R_RLA) {
			errno = EINVAL;   /* unsupported loader relocation */
			return -1;
		}
		if (bits == 64)
			*(unsigned long *)where += v;
		else if (bits == 32)
			*(unsigned int *)where += (unsigned int)v;
		else {
			errno = EINVAL;
			return -1;
		}
	}
	return 0;
}

/* ---- module init/fini: the __rtinit table ---- */

/* Call a module init/fini entry. On AIX 64-bit a function pointer IS a
 * function descriptor {entry, TOC, env} (the oracle's dlsym returns the
 * descriptor address, dataorg+8): the compiler's indirect-call sequence
 * loads entry/TOC from the pointer's target and switches r2 itself
 * (verified in the kit clang's codegen, 2026-12-09). So the call is a
 * plain indirect call through the descriptor -- no manual TOC handling. */
static void call_desc(void *desc)
{
	((void (*)(void))desc)();
}

/* Run the module's init (fini=0) or fini (fini=1) entries through its
 * __rtinit table (layout: file header). A missing table or entry is not
 * an error -- most modules have none. The descriptor slots are resolved
 * by the loader relocations (the table carries R_POS entries for them,
 * as our toolchain's linker emits): after relocate_mod the slot word
 * IS the runtime descriptor address -- do not add the delta again. */
static void run_rtinit(struct lmod *m, int fini)
{
	if (!m->data)
		return;   /* not mapped (failed open): nothing to run */
	for (int i = 0; i < m->nsyms; i++) {
		struct lsym *y = &m->syms[i];
		if (strcmp(y->name, "__rtinit"))
			continue;
		unsigned long end = (unsigned long)m->data +
			(m->bss_end - m->data_vaddr);
		unsigned char *t = (unsigned char *)y->value + m->ddelta;
		if (t < m->data || t + 16 > end)
			return;   /* table outside the mapped data: skip */
		unsigned long off = fini ? be32(t + 12) : be32(t + 8);
		if (!off || t + off + 8 > end)
			return;
		unsigned long desc = be64(t + off);
		if (!desc)
			return;
		call_desc((void *)desc);
		return;
	}
}

/* ---- loading ---- */

struct open_ctx {
	struct lmod *tree;   /* every module loaded by this open (flat list) */
	int depth;
};

static struct lmod *find_in_tree(struct open_ctx *ctx, const char *spec)
{
	for (struct lmod *m = ctx->tree; m; m = m->next)
		if (!m->broken && !strcmp(m->spec, spec))
			return m;
	return 0;
}

/* Unmap and free a whole open's module list. fini=1 runs the fini
 * entries first (in the modules' own code, before anything is unmapped).
 * Deps belong to the open and die with it *(assumed)*: the oracle's
 * unload leaves the module listed, but our deps have no other owner.
 * Broken modules (relocation failed) are skipped in the fini pass:
 * their __rtinit descriptor slots may hold unrelocated link-time vaddrs
 * (small integers), and calling one faults (reproduced by kmodload's
 * libparent/libx fixture, 2026-12-09). */
static void unload_tree(struct lmod *head, int fini)
{
	if (fini)
		for (struct lmod *m = head; m; m = m->next)
			if (!m->broken)
				run_rtinit(m, 1);
	for (struct lmod *m = head; m;) {
		struct lmod *n = m->next;
		if (m->text_base)
			__k_munmap(m->text_base, m->text_len);
		if (m->data_base)
			__k_munmap(m->data_base, m->data_len);
		if (m->img_base)
			__k_munmap(m->img_base, m->img_len);
		free(m->spec);
		free(m->file);
		free(m->member);
		free(m->imp_base);
		free(m->imp_mem);
		free(m->deps);
		free(m->syms);
		free(m);
		m = n;
	}
}

/* Load one module for an open. On failure returns 0 with errno set.
 * Before the module joins ctx->tree it owns its own state and frees it
 * on failure; once it is in the tree, the tree owns it (the caller
 * frees the whole tree on any failure). Deps are loaded recursively
 * (spec-deduped in the tree, depth-bounded); a failed dep leaves NULL
 * and does not fail the open. */
static struct lmod *open_mod(const char *spec, struct open_ctx *ctx)
{
	if (ctx->depth >= LMOD_DEPTH) {
		errno = EACCES;
		return 0;
	}
	struct lmod *m = xmalloc(sizeof *m);
	memset(m, 0, sizeof *m);
	m->spec = xstrdup(spec);

	/* "path" or "path(member)" -- the oracle's member syntax. */
	const char *lp = strchr(spec, '(');
	if (lp && spec[strlen(spec) - 1] == ')') {
		size_t fl = lp - spec;
		m->file = xmalloc(fl + 1);
		memcpy(m->file, spec, fl), m->file[fl] = 0;
		m->member = xstrdup(lp + 1);
		m->member[strlen(m->member) - 1] = 0;
	} else {
		m->file = xstrdup(spec);
	}

	unsigned long fsize;
	unsigned char *base = map_file(m->file, &fsize);
	if (!base)
		goto fail;
	unsigned long msize = fsize;
	unsigned char *img = base;
	if (m->member) {
		img = archive_member(base, fsize, m->member, &msize);
		if (!img)
			goto fail_unmap;
	}
	m->img = img;
	m->img_base = base;
	m->img_len = (fsize + K_PAGE - 1) & ~(K_PAGE - 1);
	m->img_size = msize;

	if (parse(m))
		goto fail_unmap;
	if (map_sections(m))
		goto fail_unmap;

	/* join the tree before deps (cycles resolve like aixemu) */
	m->next = ctx->tree;
	ctx->tree = m;

	/* dependencies: "base(mem)" or "base". A dep that fails to load
	 * stays NULL (its imports unresolved); the open continues. */
	ctx->depth++;
	for (int i = 1; i < m->nimp; i++) {
		const char *b = m->imp_base[i];
		if (!b[0] || !strcmp(b, ".") || !strcmp(b, "..") ||
		    (!strcmp(b, "unix") && !m->imp_mem[i][0]))
			continue;
		char dep[1024];
		if (m->imp_mem[i][0])
			snprintf(dep, sizeof dep, "%s(%s)", b, m->imp_mem[i]);
		else
			snprintf(dep, sizeof dep, "%s", b);
		struct lmod *d = find_in_tree(ctx, dep);
		if (!d)
			d = open_mod(dep, ctx);
		m->deps[i] = d;
	}
	ctx->depth--;

	if (relocate_mod(m, ctx->depth)) {
		m->broken = 1;   /* stays in the tree (freed by the caller) */
		return 0;
	}
	run_rtinit(m, 0);   /* constructors run on open (oracle: kloader-dl) */
	return m;

fail_unmap:
	if (m->img_base)
		__k_munmap(m->img_base, m->img_len);
fail:
	free(m->spec);
	free(m->file);
	free(m->member);
	free(m->imp_base);
	free(m->imp_mem);
	free(m->deps);
	free(m->syms);
	free(m);
	return 0;
}

long __aix_loader_open(const char *spec, void **img_out)
{
	if (!spec || !*spec) {
		errno = EINVAL;
		return -EINVAL;
	}
	long slot = slot_alloc();
	if (!slot) {
		errno = ENOMEM;
		return -ENOMEM;
	}
	struct open_ctx ctx = {0, 0};
	struct lmod *m = open_mod(spec, &ctx);
	if (!m) {
		int e = errno ? errno : EACCES;
		unload_tree(ctx.tree, 0);
		return -e;
	}
	m->tree = ctx.tree;
	registry[slot - 1] = m;
	m->handle = slot;
	if (img_out)
		*img_out = m->img;
	return slot;
}

void *__aix_loader_sym(long handle, const char *name)
{
	struct lmod *m = slot_get(handle);
	if (!m || !name) {
		errno = EINVAL;
		return 0;
	}
	struct lmod *owner = 0;
	struct lsym *y = find_export_in(m, name, 0, &owner);
	return y ? (void *)export_addr(owner, y, 0) : 0;
}

int __aix_loader_info(long handle, char *buf)
{
	struct lmod *m = slot_get(handle);
	if (!m || !buf) {
		errno = EINVAL;
		return -EINVAL;
	}
	struct aix_loader_info *li = (struct aix_loader_info *)buf;
	li->li_next = 0;
	li->li_flags = 0;
	li->li_fd = -1;
	li->li_textorg = m->text;
	li->li_textsize = m->text_size;
	li->li_dataorg = m->data;
	li->li_datasize = m->bss_end - m->data_vaddr;
	strcpy(li->li_filename, m->file);
	return 0;
}

int __aix_loader_close(long handle)
{
	struct lmod *m = slot_get(handle);
	if (!m) {
		errno = EINVAL;
		return -EINVAL;
	}
	registry[handle - 1] = 0;
	unload_tree(m->tree, 1);
	return 0;
}

long __aix_loader_data_base(long handle)
{
	struct lmod *m = slot_get(handle);
	if (!m) {
		errno = EINVAL;
		return 0;
	}
	return (long)m->data;
}