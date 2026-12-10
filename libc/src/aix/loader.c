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
 *  - Registry/module-table mutations are __lock-guarded (task-3 ruling
 *    (d)); module loading itself (I/O, mapping, relocations, init) runs
 *    outside the lock, so two concurrent opens of the SAME module may
 *    double-load (v1: the single-threaded loader contract covers the
 *    API layer; a reentrant init entry sees the registered module).
 *    A module is linked into the table while it loads, so a cyclic
 *    dependency binds to the in-progress module (no second copy), and
 *    a reentrant open of it before it is ready fails EBUSY *(assumed)*.
 *    Reference cycles are not formed: a cyclic import holds no
 *    reference.
 *  - A dependency that fails to load leaves its imports unresolved
 *    (0); the open itself still succeeds (deferred-import behaviour,
 *    as in aixemu). Deferred imports resolve within the open's module
 *    tree, not process-wide.
 */
#include <dlfcn.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ldr.h>
#include "kernel.h"
#include "loader.h"
#include "lock.h"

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
	long handle;          /* registry slot + 1; 0 while loading */
	struct lmod *next;    /* module-list link (mod_list) */
	char *canon;          /* canonical identity path (realpath'd) */
	int refs;             /* reference count: handles + load refs + deps */
	int broken;           /* relocation failed: never registered; fini skipped */
	int loading;          /* linked in mod_list but not yet ready (deps,
			       * relocations in progress) */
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
	unsigned long entry_vaddr; /* o_entry descriptor vaddr; 0 = none */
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

/* ---- module table + handle registry (task-3 ruling: identity +
 * refcount) ----
 *
 * Module identity: the canonicalized file path (realpath, so
 * "./libgreet.a", "libgreet.a" and the absolute path are one module)
 * plus the member name (NULL for a plain-file open -- plain and member
 * opens are DISTINCT identities, ruling (b)). Every open of an identity
 * found in the table takes a reference on the SAME module: one mapping,
 * one state, one loadquery record; the fini entries run when the last
 * reference goes (IBM refcount parity, VM-observed). A handle slot is
 * one reference; a load() reference is held by the table itself (unload
 * is a no-op by contract, so it is never dropped); a dependency
 * reference belongs to its parent.
 *
 * Registry mutations are __lock-guarded; module loading (I/O, mapping,
 * relocations, init entries) runs OUTSIDE the lock -- fini entries run
 * foreign code, and a reentrant loader call must not deadlock. */
static volatile int __loader_lock;

static struct lmod *registry[LMOD_MAX];   /* handle slots */
static struct lmod *mod_list;             /* every loaded module */

static struct lmod *slot_get(long handle)
{
	return handle > 0 && handle <= LMOD_MAX ? registry[handle - 1] : 0;
}

static long slot_alloc_locked(void)
{
	for (int i = 0; i < LMOD_MAX; i++)
		if (!registry[i])
			return i + 1;
	return 0;
}

/* Identity lookup (caller holds the lock). */
static struct lmod *find_mod_locked(const char *canon, const char *member)
{
	for (struct lmod *m = mod_list; m; m = m->next)
		if (!strcmp(m->canon, canon) &&
		    (member ? (m->member && !strcmp(m->member, member))
			    : !m->member))
			return m;
	return 0;
}

/* Canonical identity path: the realpath (cwd + symlinks resolved, so
 * the relative/absolute forms of one file are one module); a path that
 * cannot be realpath'd (missing etc.) keys on the raw string -- a
 * failed open registers nothing, so the fallback is never consulted
 * twice. */
static void canon_of(const char *file, char *buf, size_t n)
{
	if (!realpath(file, buf))
		snprintf(buf, n, "%s", file);
}

static void mod_unlink_locked(struct lmod *m)
{
	struct lmod **q = &mod_list;
	while (*q && *q != m)
		q = &(*q)->next;
	if (*q == m)
		*q = m->next;
}

/* Link a module into the table (refs must already count the opener's
 * reference). create_mod links it while still loading (m->loading), so
 * a cyclic dependency or a reentrant open finds the in-progress
 * identity instead of loading a second copy. */
static void mod_register(struct lmod *m)
{
	__lock(&__loader_lock);
	m->next = mod_list;
	mod_list = m;
	__unlock(&__loader_lock);
}

/* Drop one reference. Returns the module for destruction (unlinked,
 * refs==0) or 0 when it is still referenced. */
static struct lmod *mod_put(struct lmod *m)
{
	__lock(&__loader_lock);
	if (--m->refs > 0) {
		__unlock(&__loader_lock);
		return 0;
	}
	mod_unlink_locked(m);
	__unlock(&__loader_lock);
	return m;
}

/* Free a module that never registered (refs==0, unlinked): release the
 * dependency references, then unmap + free. Broken modules skip their
 * fini entries: their __rtinit descriptor slots may hold unrelocated
 * link-time vaddrs (small integers), and calling one faults (reproduced
 * by kmodload's libparent/libx fixture, 2026-12-09; ruling (c)). */
static void run_rtinit(struct lmod *m, int fini);
static void mod_destroy(struct lmod *m);
static void mod_free_own(struct lmod *m)
{
	for (int i = 0; i < m->nimp; i++)
		if (m->deps[i]) {
			struct lmod *d = mod_put(m->deps[i]);
			if (d)
				mod_destroy(d);
		}
	if (m->text_base)
		__k_munmap(m->text_base, m->text_len);
	if (m->data_base)
		__k_munmap(m->data_base, m->data_len);
	if (m->img_base)
		__k_munmap(m->img_base, m->img_len);
	free(m->canon);
	free(m->spec);
	free(m->file);
	free(m->member);
	free(m->imp_base);
	free(m->imp_mem);
	free(m->deps);
	free(m->syms);
	free(m);
}

/* Destroy a module whose last reference just went (unlinked, refs==0):
 * fini entries first (in the module's own code, before anything is
 * unmapped), then the dependency references, then unmap + free. */
static void mod_destroy(struct lmod *m)
{
	if (!m->broken)
		run_rtinit(m, 1);
	mod_free_own(m);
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

/* Allocation failure is an open failure (ENOMEM), not a process abort:
 * the callers unwind the partial module. */
static void *xmalloc(size_t n)
{
	void *p = malloc(n);
	if (!p)
		errno = ENOMEM;
	return p;
}

static char *xstrdup(const char *s)
{
	size_t n = strlen(s) + 1;
	char *d = xmalloc(n);
	if (d)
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
		/* oracle (obs 9/10): a missing file is ENOENT; anything
		 * else that stops the load is the non-archive answer
		 * EACCES (kloader-dl observed dlopen("/tmp")=13 on both
		 * libcs). A directory is the common case: AIX opens and
		 * seeks it fine and its mmap fails ENODEV (handled below);
		 * Linux fails the open with EISDIR. */
		errno = errno == ENOENT ? ENOENT : EACCES;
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
		/* AIX open/seek a directory fine; its mmap fails ENODEV --
		 * the oracle's non-archive answer is EACCES (obs 10). ENOMEM
		 * is real resource exhaustion: pass it through. */
		if (errno != ENOMEM)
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
	/* every member header takes at least 112 bytes, so a chain longer
	 * than arsize/112 links back on itself: malformed, not "absent" */
	for (unsigned long hops = 0; off && off + 112 < arsize; hops++) {
		if (hops > arsize / 112) {
			errno = EINVAL;
			return 0;
		}
		unsigned char *h = ar + off;
		unsigned long msize = decnum(h, 20), next = decnum(h + 20, 20);
		unsigned long namlen = decnum(h + 108, 4);
		if (namlen == strlen(member) && namlen <= arsize - off - 112 &&
		    !memcmp(h + 112, member, namlen)) {
			unsigned long data = off + 112 + namlen + (namlen & 1) + 2;
			if (data > arsize || msize > arsize - data) {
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
	/* o_snentry (+32) / o_entry (+80) of the 64-bit auxiliary header:
	 * the entry descriptor's vaddr when the module has one (our kit's
	 * -shared modules have none: o_snentry 0, o_entry -1) */
	if (opthdr >= 88 && be16(f + 24 + 32) && be64(f + 24 + 80) != ~0UL)
		m->entry_vaddr = be64(f + 24 + 80);
	unsigned char *ldr = 0;
	unsigned long ldroff = 0, ldrsize = 0;
	int have_ldr = 0;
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
			have_ldr = 1, ldroff = off, ldrsize = size;
	}
	if (!m->bss_end)
		m->bss_end = m->data_vaddr + m->data_size;
	/* the data mapping is sized from bss_end, and data_size bytes are
	 * copied into it: the extent must cover the initialized data */
	if (!m->text_size || !m->data_vaddr || !have_ldr || m->bss_end < m->data_vaddr ||
	    m->bss_end - m->data_vaddr < m->data_size) {
		errno = EINVAL;   /* structurally broken module */
		return -1;
	}
	/* wrap-safe span checks: off + size <= img_size */
	if (m->text_size > m->img_size || m->text_off > m->img_size - m->text_size ||
	    m->data_size > m->img_size || m->data_off > m->img_size - m->data_size ||
	    ldrsize < 56 || ldrsize > m->img_size || ldroff > m->img_size - ldrsize) {
		errno = EINVAL;
		return -1;
	}
	ldr = f + ldroff;

	/* loader header (64-bit): l_nsyms +4, l_nreloc +8, l_istlen +12,
	 * l_nimpid +16, l_stlen +20, then the four 64-bit offsets. Every
	 * table must lie inside the loader section (wrap-safe). */
	m->nsyms = be32(ldr + 4);
	m->nreloc = be32(ldr + 8);
	unsigned long istlen = be32(ldr + 12), stlen = be32(ldr + 20);
	m->nimp = be32(ldr + 16);
	unsigned long impoff = be64(ldr + 24), stoff = be64(ldr + 32),
		      symoff = be64(ldr + 40), rldoff = be64(ldr + 48);
	if (impoff > ldrsize || istlen > ldrsize - impoff ||
	    stoff > ldrsize || stlen > ldrsize - stoff ||
	    m->nsyms < 0 || symoff > ldrsize ||
	    (ldrsize - symoff) / 24 < (unsigned long)m->nsyms ||
	    rldoff > ldrsize || (ldrsize - rldoff) / 16 < m->nreloc ||
	    m->nimp < 0 || (unsigned long)m->nimp > istlen) {
		errno = EINVAL;   /* each import needs at least its NULs */
		return -1;
	}
	size_t nslot = m->nimp ? m->nimp : 1;
	m->imp_base = xmalloc(sizeof(char *) * nslot);
	m->imp_mem = xmalloc(sizeof(char *) * nslot);
	/* zeroed dep slots: deps[0] is never written (the dep loop starts
	 * at 1 -- imp 0 is the path list) and find_export_in walks every
	 * slot (kloader-dl exposed the garbage pointer) */
	m->deps = calloc(nslot, sizeof(struct lmod *));
	if (!m->imp_base || !m->imp_mem || !m->deps) {
		errno = ENOMEM;
		return -1;
	}
	/* import strings: three NUL-terminated strings per import (path
	 * list, base, member), each terminated inside the l_istlen table */
	char *p = (char *)ldr + impoff, *pend = p + istlen;
	for (int i = 0; i < m->nimp; i++) {
		for (int j = 0; j < 3; j++) {
			char *nul = p < pend ? memchr(p, 0, pend - p) : 0;
			if (!nul) {
				errno = EINVAL;
				return -1;
			}
			if (j == 1)
				m->imp_base[i] = p;
			else if (j == 2)
				m->imp_mem[i] = p;
			p = nul + 1;
		}
	}
	m->syms = calloc(m->nsyms ? m->nsyms : 1, sizeof(struct lsym));
	if (!m->syms) {
		errno = ENOMEM;
		return -1;
	}
	const char *st = (char *)ldr + stoff;
	for (int i = 0; i < m->nsyms; i++) {
		unsigned char *s = ldr + symoff + 24 * i;
		struct lsym *y = &m->syms[i];
		unsigned long noff = be32(s + 8);
		/* the name must start and end (NUL) inside l_stlen */
		if (noff >= stlen || !memchr(st + noff, 0, stlen - noff)) {
			errno = EINVAL;
			return -1;
		}
		y->value = be64(s);
		y->name = st + noff;
		y->scnum = (short)be16(s + 12);
		y->type = s[14];
		y->cls = s[15];
		y->ifile = (int)be32(s + 16);
		/* an import names its import file (0 = deferred) */
		if ((y->type & L_IMPORT) && (y->ifile < 0 || (y->ifile > 0 && y->ifile >= m->nimp))) {
			errno = EINVAL;
			return -1;
		}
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

/* ---- running-libc import binding (task 3, design choice (a')) ----
 * A loaded module's libc.a imports bind to the RUNNING libc's own
 * exports: dlopen runs inside the running libc, so its exports are
 * resolvable relative to its own image -- no second mapping, no
 * duplicated state (a file-based binding would double-map libc and
 * leave the copy's /unix imports unbound, so its printf would still
 * fault). The literal self-parse (bounded backwards scan for the XCOFF
 * magic, parse the module's own loader section) is impossible under
 * aixemu: map_module maps text+data only -- the file image and the
 * loader section are not in guest memory (aixemu/xcoff.c) -- so the
 * table is built at link time instead: libc/build.sh nm's the linked
 * module and generates the export table (name -> link-time value)
 * relative to an anchor; the runtime delta = &anchor - anchor vaddr.
 * Every export a program can import is a .data/.bss symbol (function
 * descriptor or data), so one data-section delta covers the table.
 *
 * Binding order (plan): mini-loader tree first (dep module, then the
 * open's deferred tree search), then the running libc; /unix imports
 * stay unresolved (v1: no guest-side /unix symbol table). */
struct aixlibc_xport {
	const char *name;
	unsigned long vaddr;
};
extern const struct aixlibc_xport __aixlibc_xport[];
extern const unsigned long __aixlibc_xport_anchor;
extern const unsigned int __aixlibc_xport_count;

static char __aix_export_anchor;   /* vaddr baked in by libc/build.sh */

static unsigned long self_export(const char *name)
{
	unsigned int lo = 0, hi = __aixlibc_xport_count;
	unsigned long d = (unsigned long)&__aix_export_anchor -
		__aixlibc_xport_anchor;
	while (lo < hi) {
		unsigned int mid = lo + (hi - lo) / 2;
		int c = strcmp(__aixlibc_xport[mid].name, name);
		if (c == 0)
			return __aixlibc_xport[mid].vaddr + d;
		if (c < 0)
			lo = mid + 1;
		else
			hi = mid;
	}
	return 0;
}

/* A libc.a(shr_64.o) (or member-less libc.a) import: bound to the
 * running libc, never loaded from a file. */
static int is_libc_import(struct lmod *m, int f)
{
	return !strcmp(m->imp_base[f], "libc.a") &&
	       (!m->imp_mem[f][0] || !strcmp(m->imp_mem[f], "shr_64.o"));
}

/* The module behind import id f: the referenced dependency, else (a
 * cyclic import, which holds no reference) the in-progress or loaded
 * module of that identity, looked up now. */
static struct lmod *dep_of(struct lmod *m, int f)
{
	if (m->deps[f])
		return m->deps[f];
	if (!m->imp_base[f][0])
		return 0;
	char dcanon[4096];
	canon_of(m->imp_base[f], dcanon, sizeof dcanon);
	__lock(&__loader_lock);
	struct lmod *d = find_mod_locked(dcanon,
					 m->imp_mem[f][0] ? m->imp_mem[f] : 0);
	__unlock(&__loader_lock);
	return d;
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
	int f = y->ifile;   /* 0 (deferred) or a valid import id: parse */
	struct lmod *dm;
	if (f > 0 && f < m->nimp && is_libc_import(m, f)) {
		/* the running libc first: a libc.a copy elsewhere in the
		 * tree must not shadow it (single-instance contract) */
		a = self_export(y->name);
	} else if (f > 0 && f < m->nimp && !strcmp(m->imp_base[f], "unix") &&
	    !m->imp_mem[f][0]) {
		/* kernel import: unresolved in v1 */
	} else if (f > 0 && f < m->nimp && (dm = dep_of(m, f))) {
		struct lsym *e = find_export(dm, y->name);
		if (e)
			a = export_addr(dm, e, depth + 1);
	}
	if (!a) {
		struct lmod *owner = 0;
		struct lsym *e = find_export_in(m, y->name, 0, &owner);
		if (e)
			a = export_addr(owner, e, depth);
	}
	if (!a) {
		/* then the running libc's own exports (task 3 binding
		 * order): libc.a-sourced or source-less (deferred) imports */
		int src = f == 0 || (f > 0 && f < m->nimp &&
			(!m->imp_base[f][0] || is_libc_import(m, f)));
		if (src)
			a = self_export(y->name);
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
		if (bits != 64 && bits != 32) {
			errno = EINVAL;   /* unsupported operand width */
			return -1;
		}
		/* bound the whole operand: a broken relocation must not write
		 * wild (every legitimate target lies in the module's text or
		 * data mapping; bound at the mapping ends, not the section
		 * starts) */
		unsigned long w = bits / 8;
		int in_t = where >= m->text_base && where <= m->text_base + m->text_len &&
			   (unsigned long)(m->text_base + m->text_len - where) >= w;
		int in_d = where >= m->data_base && where <= m->data_base + m->data_len &&
			   (unsigned long)(m->data_base + m->data_len - where) >= w;
		if (!in_t && !in_d) {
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
		else
			*(unsigned int *)where += (unsigned int)v;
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
	int depth;
};

/* Create one module: map, parse, load deps, relocate, register, run the
 * init entries. On success returns the module with refs==1 (the opener's
 * reference) registered in mod_list; on failure returns 0 with errno
 * set and everything created during the attempt released (a broken
 * module never reaches mod_list). Deps are identity-deduped in the
 * module table (depth-bounded); a failed dep leaves NULL (its imports
 * unresolved) and does not fail the open. `canon`/`member`: the module's
 * identity (canon_of(file) + the member name, NULL for a plain-file
 * open -- load() without L_LOADMEMBER, where the whole spec is the file
 * name; oracle ENOENT). */
static struct lmod *create_mod(const char *spec, const char *canon,
			       const char *member, struct open_ctx *ctx)
{
	if (ctx->depth >= LMOD_DEPTH) {
		errno = EACCES;
		return 0;
	}
	struct lmod *m = calloc(1, sizeof *m);
	if (!m) {
		errno = ENOMEM;
		return 0;
	}
	m->spec = xstrdup(spec);
	m->canon = xstrdup(canon);
	if (member)
		m->member = xstrdup(member);

	/* the file part of the spec (for ld_info + the file open) */
	const char *lp = member ? strchr(spec, '(') : 0;
	if (lp && spec[strlen(spec) - 1] == ')') {
		size_t fl = lp - spec;
		m->file = xmalloc(fl + 1);
		if (m->file)
			memcpy(m->file, spec, fl), m->file[fl] = 0;
	} else {
		m->file = xstrdup(spec);
	}
	if (!m->spec || !m->canon || (member && !m->member) || !m->file)
		goto fail;   /* errno ENOMEM (xmalloc) */

	unsigned long fsize;
	unsigned char *base = map_file(m->file, &fsize);
	if (!base)
		goto fail;
	/* own the mapping before anything else can fail */
	m->img_base = base;
	m->img_len = (fsize + K_PAGE - 1) & ~(K_PAGE - 1);
	unsigned long msize = fsize;
	unsigned char *img = base;
	if (m->member) {
		img = archive_member(base, fsize, m->member, &msize);
		if (!img)
			goto fail;
	}
	m->img = img;
	m->img_size = msize;

	if (parse(m))
		goto fail;
	if (map_sections(m))
		goto fail;

	/* link the identity now, still loading: a cyclic dependency finds
	 * it (and binds to it without a reference, dep_of) instead of
	 * loading a second copy; a reentrant open of it is refused until
	 * it is ready (loader_open) */
	m->refs = 1;   /* the opener's reference */
	m->loading = 1;
	mod_register(m);

	/* dependencies: "base(mem)" or "base", identity-deduped in the
	 * module table. A dep that fails to load stays NULL (its imports
	 * unresolved); the open continues. libc.a imports bind to the
	 * running libc (resolve), never to a file copy. */
	ctx->depth++;
	for (int i = 1; i < m->nimp; i++) {
		const char *b = m->imp_base[i];
		if (!b[0] || !strcmp(b, ".") || !strcmp(b, "..") ||
		    (!strcmp(b, "unix") && !m->imp_mem[i][0]) ||
		    is_libc_import(m, i))
			continue;
		char dep[1024];
		if (m->imp_mem[i][0])
			snprintf(dep, sizeof dep, "%s(%s)", b, m->imp_mem[i]);
		else
			snprintf(dep, sizeof dep, "%s", b);
		char dcanon[4096];
		canon_of(b, dcanon, sizeof dcanon);
		struct lmod *d;
		int cyclic = 0;
		__lock(&__loader_lock);
		d = find_mod_locked(dcanon, m->imp_mem[i][0] ? m->imp_mem[i] : 0);
		if (d && d->loading)
			cyclic = 1;   /* an ancestor in this open: no reference */
		else if (d)
			d->refs++;    /* the parent's reference */
		__unlock(&__loader_lock);
		if (cyclic)
			continue;
		if (!d) {
			d = create_mod(dep, dcanon,
				       m->imp_mem[i][0] ? m->imp_mem[i] : 0, ctx);
			/* a created dep carries refs==1: the parent's */
		}
		m->deps[i] = d;
	}
	ctx->depth--;

	if (relocate_mod(m, ctx->depth)) {
		/* keep the relocation errno across cleanup: a dependency's
		 * fini may run and touch errno */
		int e = errno;
		__lock(&__loader_lock);
		mod_unlink_locked(m);
		__unlock(&__loader_lock);
		m->broken = 1;   /* never ready; fini skipped at free */
		mod_free_own(m);
		errno = e;
		return 0;
	}
	m->loading = 0;
	run_rtinit(m, 0);   /* constructors run on open (oracle: kloader-dl);
			     * ready first, so a reentrant init sees it */
	return m;

fail:
	{
		int e = errno;
		if (m->text_base)
			__k_munmap(m->text_base, m->text_len);
		if (m->data_base)
			__k_munmap(m->data_base, m->data_len);
		if (m->img_base)
			__k_munmap(m->img_base, m->img_len);
		free(m->canon);
		free(m->spec);
		free(m->file);
		free(m->member);
		free(m->imp_base);
		free(m->imp_mem);
		free(m->deps);
		free(m->syms);
		free(m);
		errno = e;
	}
	return 0;
}

/* Split a spec into (file, member) and canonicalize the file for the
 * module identity. The member is returned without its trailing ')'.
 * Returns 0 on success. */
static int spec_identity(const char *spec, int want_member, char *file,
			 size_t fn, char *canon, size_t cn,
			 char *member, size_t mn)
{
	const char *lp = want_member ? strchr(spec, '(') : 0;
	if (lp && spec[strlen(spec) - 1] == ')') {
		size_t fl = lp - spec;
		if (fl >= fn)
			return -1;
		memcpy(file, spec, fl), file[fl] = 0;
		size_t ml = strlen(spec) - 1 - (lp + 1 - spec);
		if (ml >= mn)
			return -1;
		memcpy(member, lp + 1, ml), member[ml] = 0;
	} else {
		if (strlen(spec) >= fn)
			return -1;
		strcpy(file, spec);
		member[0] = 0;
	}
	canon_of(file, canon, cn);
	return 0;
}

/* The common open path: identity lookup first (an existing module takes
 * a reference -- one mapping, one state), else create. Returns the
 * handle or -errno. */
static long loader_open(const char *spec, int want_member, void **img_out)
{
	if (!spec || !*spec) {
		errno = EINVAL;
		return -EINVAL;
	}
	char file[4096], canon[4096], member[2048];
	if (spec_identity(spec, want_member, file, sizeof file,
			  canon, sizeof canon, member, sizeof member)) {
		errno = EINVAL;
		return -EINVAL;
	}
	__lock(&__loader_lock);
	struct lmod *m = find_mod_locked(canon, member[0] ? member : 0);
	if (m && m->loading) {
		/* a reentrant open (e.g. from a dependency's constructor) of
		 * a module whose open is still in progress: its relocations
		 * are not done, so no usable handle exists yet. Refused
		 * rather than loading a second copy; errno *(assumed)* --
		 * the AIX answer for this case is not observed. */
		__unlock(&__loader_lock);
		errno = EBUSY;
		return -EBUSY;
	}
	if (m) {
		long slot = slot_alloc_locked();
		if (!slot) {
			__unlock(&__loader_lock);
			errno = ENOMEM;
			return -ENOMEM;
		}
		m->refs++;
		registry[slot - 1] = m;
		m->handle = slot;
		__unlock(&__loader_lock);
		if (img_out)
			*img_out = m->img;
		return slot;
	}
	__unlock(&__loader_lock);

	struct open_ctx ctx = {0};
	m = create_mod(spec, canon, member[0] ? member : 0, &ctx);
	if (!m) {
		int e = errno ? errno : EACCES;
		return -e;
	}
	__lock(&__loader_lock);
	long slot = slot_alloc_locked();
	if (!slot) {
		/* no slot: give the reference back (the module may still
		 * be referenced elsewhere; at refs==0 it is destroyed) */
		__unlock(&__loader_lock);
		struct lmod *dead = mod_put(m);
		if (dead)
			mod_destroy(dead);
		errno = ENOMEM;
		return -ENOMEM;
	}
	registry[slot - 1] = m;
	m->handle = slot;
	__unlock(&__loader_lock);
	if (img_out)
		*img_out = m->img;
	return slot;
}

long __aix_loader_open(const char *spec, void **img_out)
{
	return loader_open(spec, 1, img_out);
}

long __aix_loader_open_plain(const char *spec, void **img_out)
{
	return loader_open(spec, 0, img_out);
}

/* Drop a handle slot WITHOUT releasing the module reference -- load()
 * hands out no handle; the module's reference belongs to the module
 * table (the load cache IS the table now), and unload is a no-op by
 * contract, so the reference is never dropped. */
void __aix_loader_slot_drop(long handle)
{
	__lock(&__loader_lock);
	if (handle > 0 && handle <= LMOD_MAX && registry[handle - 1])
		registry[handle - 1] = 0;
	__unlock(&__loader_lock);
}

int __aix_loader_live(long handle)
{
	__lock(&__loader_lock);
	int live = slot_get(handle) != 0;
	__unlock(&__loader_lock);
	return live;
}

void *__aix_loader_sym(long handle, const char *name)
{
	__lock(&__loader_lock);
	struct lmod *m = slot_get(handle);
	__unlock(&__loader_lock);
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
	__lock(&__loader_lock);
	struct lmod *m = slot_get(handle);
	__unlock(&__loader_lock);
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

/* Close one handle reference. The module is destroyed (fini entries,
 * unmapping) only when the last reference goes -- IBM refcount parity
 * (VM-observed: the dtor runs on the LAST close). The fini runs outside
 * the lock: it is foreign code, and a reentrant loader call must not
 * deadlock. */
int __aix_loader_close(long handle)
{
	__lock(&__loader_lock);
	struct lmod *m = slot_get(handle);
	if (!m) {
		__unlock(&__loader_lock);
		errno = EINVAL;
		return -EINVAL;
	}
	registry[handle - 1] = 0;
	__unlock(&__loader_lock);
	struct lmod *dead = mod_put(m);
	if (dead)
		mod_destroy(dead);
	return 0;
}

long __aix_loader_data_base(long handle)
{
	__lock(&__loader_lock);
	struct lmod *m = slot_get(handle);
	__unlock(&__loader_lock);
	if (!m) {
		errno = EINVAL;
		return 0;
	}
	return (long)m->data;
}

/* load()'s return value: the module's entry point (the relocated entry
 * descriptor, a function pointer) when it has one, else its data base.
 * Per IBM's public load() documentation *(assumed)*; only the data-base
 * case is VM-observed (obs 12: our kit's -shared modules carry no
 * entry point). */
static unsigned long load_value(struct lmod *m)
{
	return m->entry_vaddr ? m->entry_vaddr + m->ddelta
			      : (unsigned long)m->data;
}

static long loader_load_value(long handle)
{
	__lock(&__loader_lock);
	struct lmod *m = slot_get(handle);
	__unlock(&__loader_lock);
	return m ? (long)load_value(m) : 0;
}
/* ==========================================================================
 * PUBLIC API (Task 2): dlopen/dlsym/dlclose/dlerror + the load family,
 * over the core above. Oracle: kloader-dl 13/13 on real AIX 7.2 TL4 SP2
 * (docs/abi/aixlibc.md § Loader interface; vm-probe-evidence.md) -- every
 * oracle-pinned behaviour is marked (obs N) with the observation number.
 *
 * Handle model (plan design decision #4): our own table, small-integer
 * handles (the core's slot+1, cast to void*); values need not match
 * IBM's -- programs treat handles opaquely. A new handle per dlopen call
 * (obs 3); after a dlclose a new dlopen may reuse the lowest free slot
 * -- VERIFIED on the VM (kmodref probe under LIBPATH, AIX 7.2 TL4 SP2:
 * dlopen-after-close reused the handle, matching IBM's observed reuse;
 * docs/abi/aixlibc.md § Implementation status; m2-vm-results.md).
 *
 * Single-threaded contract (file header): the dlerror state is
 * unguarded; module-table mutations are __lock-guarded (ruling (d)).
 * ========================================================================= */

/* L_LOADMEMBER: the oracle's single-bit scan found 0x100 the only flag
 * bit that loads "archive(member)" (kloader-dl, VM); no open header
 * defines it. */
#define L_LOADMEMBER 0x100

/* ---- dlerror state: one-shot (cleared on read; obs 1, 9) ---- */
static char dl_err_buf[256];
static char *dl_err_msg;

static void dl_seterr(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(dl_err_buf, sizeof dl_err_buf, fmt, ap);
	va_end(ap);
	dl_err_msg = dl_err_buf;
}

/* The module name a dlopen failure message refers to: the member name
 * for "archive(member)" specs (obs 9: "Cannot load module shr_64.o"),
 * else the file's basename. */
static const char *dl_modname(const char *spec, char *buf, size_t n)
{
	const char *lp = strchr(spec, '(');
	if (lp && spec[strlen(spec) - 1] == ')') {
		size_t l = strlen(spec) - 1 - (lp + 1 - spec);  /* member, no ')' */
		if (l >= n)
			l = n - 1;
		memcpy(buf, lp + 1, l);
		buf[l] = 0;
		return buf;
	}
	const char *base = strrchr(spec, '/');
	snprintf(buf, n, "%s", base ? base + 1 : spec);
	return buf;
}

void *dlopen(const char *path, int flags)
{
	(void)flags;   /* RTLD_* accepted; the member syntax is spec-driven
			* (the oracle's RTLD_MEMBER loads carry "(member)") */
	/* The loader ruling: errno untouched on success (obs 1) -- including
	 * errno left by a failed dependency load inside a successful open. */
	int saved_errno = errno;
	if (!path) {
		errno = EINVAL;
		dl_seterr("Invalid argument");
		return 0;
	}
	void *img;
	long h = __aix_loader_open(path, &img);
	if (h < 0) {
		/* capture errno before any other call (dl_modname/strerror
		 * could otherwise clobber it -- the oracle's errno values
		 * are part of the contract); restore it explicitly before
		 * returning so the contract does not depend on the
		 * helpers' internals */
		int e = errno;
		char name[256];
		dl_modname(path, name, sizeof name);
		if (e == ENOENT)
			/* obs 9: catalog-style message for a failed module
			 * load. The recorded oracle text ends "System error..."
			 * (the record truncates); reproduced as recorded,
			 * tail *(assumed)*. */
			dl_seterr("0509-022 Cannot load module %s. / 0509-026 System error...", name);
		else
			/* obs 10: EACCES -> "Permission denied" (strerror) */
			dl_seterr("%s", strerror(e));
		errno = e;
		return 0;
	}
	dl_err_msg = 0;   /* obs 1: dlerror null after a successful dlopen */
	errno = saved_errno;
	return (void *)h;   /* obs 1: small-int handle */
}

void *dlsym(void *handle, const char *name)
{
	int saved_errno = errno;
	long h = (long)handle;
	if (!__aix_loader_live(h)) {
		/* obs 11: dlsym(NULL/bogus) -> 0 + EINVAL */
		errno = EINVAL;
		dl_seterr("Invalid argument");
		return 0;
	}
	void *a = __aix_loader_sym(h, name);
	if (!a) {
		if (name) {
			/* Missing symbol (obs 6): errno untouched on AIX
			 * (not recorded); the message pattern is observed. */
			dl_seterr("Function not implemented (%s)", name);
			errno = saved_errno;
		} else {
			errno = EINVAL;
			dl_seterr("Invalid argument");
		}
	} else {
		errno = saved_errno;
	}
	return a;
}

/* Is p a ready module's load() value (entry point or data base)? The
 * oracle's unload/loadbind entry values are load() returns. (The module
 * table IS the load cache now -- task-3 ruling (a): identity +
 * refcount, no separate raw-spec cache.) */
static int known_data_base(void *p)
{
	__lock(&__loader_lock);
	int found = 0;
	for (struct lmod *m = mod_list; m; m = m->next)
		if (!m->loading && load_value(m) == (unsigned long)p) {
			found = 1;
			break;
		}
	__unlock(&__loader_lock);
	return found;
}

int dlclose(void *handle)
{
	int saved_errno = errno;
	long h = (long)handle;
	if (__aix_loader_close(h) < 0) {
		/* obs 8: second close -> r=22 (the errno value itself),
		 * errno=22, dlerror "Invalid argument" */
		errno = EINVAL;
		dl_seterr("Invalid argument");
		return EINVAL;
	}
	dl_err_msg = 0;
	errno = saved_errno;
	return 0;
}

char *dlerror(void)
{
	char *e = dl_err_msg;
	dl_err_msg = 0;
	return e;
}

/* ---- the load family ----
 * Prototypes *(assumed)*: no open header declares load/loadbind/unload
 * (the sysroot's <sys/ldr.h> has only loadquery/struct ld_info). The
 * forms below are the AIX 7.2 Technical Reference ones recorded in
 * tests/aixemu/progs/kloader-dl.c, which the oracle probe called as
 * load(path, flags, 0). LibraryPath is accepted and ignored: the oracle
 * never exercises path search, and dependencies resolve relative to the
 * cwd as the core does. */

void *load(const char *path, unsigned flags, const char *libpath)
{
	(void)libpath;
	/* obs 12: errno untouched on success (a stale 2 was observed);
	 * internal dependency-load failures must not leak out. */
	int saved_errno = errno;
	if (!path) {
		errno = EINVAL;
		return 0;
	}
	/* obs 12: without the member bit the whole string is a file name
	 * -> ENOENT (no member extraction); with it, the module identity
	 * lookup in the core makes load idempotent (a second load of the
	 * same module takes a reference on the SAME module and returns the
	 * same data base). load() hands out no handle: the module's
	 * reference belongs to the module table -- unload is a no-op by
	 * contract (obs 13: the module stays listed), so the reference is
	 * never dropped. */
	long h = (flags & L_LOADMEMBER)
		? __aix_loader_open(path, 0)
		: __aix_loader_open_plain(path, 0);
	if (h < 0)
		return 0;   /* errno from the core (obs 13: ENOENT) */
	void *db = (void *)loader_load_value(h);
	__aix_loader_slot_drop(h);
	errno = saved_errno;
	return db;   /* obs 12: the module DATA base (entryless module) */
}

int loadbind(int flag, void *export_ptr, void *import_ptr)
{
	(void)flag;   /* documented unused (kloader-dl) */
	int saved_errno = errno;
	/* obs 13: loadbind(0, entry, entry) -> 0, entry = a load() return.
	 * Bogus shapes were not observed: unknown pointers -> -1 + EINVAL
	 * *(assumed)*. */
	if (!known_data_base(export_ptr) || !known_data_base(import_ptr)) {
		errno = EINVAL;
		return -1;
	}
	errno = saved_errno;
	return 0;
}

int unload(void *fp)
{
	int saved_errno = errno;
	/* obs 13: unload(entry) -> 0, twice OK, and the module STAYS listed
	 * (a no-op after validation); unload(bogus) -> -1 + EINVAL. */
	if (!known_data_base(fp)) {
		errno = EINVAL;
		return -1;
	}
	errno = saved_errno;
	return 0;
}

/* Scope divergence (plan design decision #3, documented): our list holds
 * the modules the mini-loader loaded (dlopen and load, identity-deduped
 * -- one record per module, IBM refcount parity per the task-3 ruling).
 * The system-loaded modules (libc.a, libiconv.a, locale modules...) and
 * the main program are not reproducible from guest code -- the loader
 * block carries no module info (probe evidence: kblock-call/kloadquery).
 * The kloader-dl gate ("loadquery sees libgreet") is satisfied.
 * L_GETINFO (2) only; other commands -> -1 + EINVAL *(assumed)*. Buffer
 * validation mirrors the kernel's kloadquery (too small -> ENOMEM;
 * errno untouched on success). */
static unsigned long ld_stride(struct lmod *m)
{
	return (48 + strlen(m->file) + 1 +
		(m->member ? strlen(m->member) : 0) + 1 + 7) & ~7UL;
}

int loadquery(int cmd, void *buf, unsigned int len)
{
	int saved_errno = errno;
	if (cmd != L_GETINFO) {
		errno = EINVAL;
		return -1;
	}
	if (!buf || len < sizeof(unsigned int)) {
		errno = ENOMEM;
		return -1;
	}
	__lock(&__loader_lock);
	/* pass 1: the whole list must fit (ld_info prefix 48, measured, +
	 * filename NUL + member NUL -- sys/ldr.h -- 8-aligned stride);
	 * a partial list would look complete, so a short buffer is ENOMEM
	 * with nothing written */
	unsigned long used = 0;
	for (struct lmod *m = mod_list; m; m = m->next)
		if (!m->loading)
			used += ld_stride(m);
	if (used > len) {
		__unlock(&__loader_lock);
		errno = ENOMEM;
		return -1;
	}
	/* pass 2: fill + chain (next offset, 0 for the last) */
	unsigned long off = 0;
	struct aix_loader_info *li = 0;
	for (struct lmod *m = mod_list; m; m = m->next) {
		if (m->loading)
			continue;
		unsigned long stride = ld_stride(m);
		if (li)
			li->li_next = (unsigned int)((char *)buf + off - (char *)li);
		li = (struct aix_loader_info *)((char *)buf + off);
		li->li_next = 0;
		li->li_flags = 0;
		li->li_fd = -1;
		li->li_textorg = m->text;
		li->li_textsize = m->text_size;
		li->li_dataorg = m->data;
		li->li_datasize = m->bss_end - m->data_vaddr;
		size_t fl = strlen(m->file) + 1;
		memcpy(li->li_filename, m->file, fl);
		strcpy(li->li_filename + fl, m->member ? m->member : "");
		off += stride;
	}
	if (!li)
		*(unsigned int *)buf = 0;   /* empty list */
	__unlock(&__loader_lock);
	errno = saved_errno;
	return 0;
}
