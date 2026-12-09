/* aixlibc: nlist64 — the XCOFF symbol-table reader
 * (missing-exports plan, Task 5 / wave 4).
 *
 * Who imports it (usage analysis §2 #70): kdb_64 (the kernel debugger)
 * and 5 libpthreads.a members import nlist64 from libc.a(shr_64.o).
 * The contract is <nlist.h> (AIX 7.2, private reference; the open
 * sysroot carries no nlist.h):
 *   struct nlist64 { union { char *_n_name; } _n; long long n_value;
 *       short n_scnum; union { unsigned short _n_type; } _n_tylc;
 *       char n_sclass; char n_numaux; };
 *   int nlist64(const char *file, struct nlist64 *nl);
 * and the header's semantics comment: "A 32-bit program must use
 * nlist64(), and struct nlist64, to read an XCOFF64 file. A 64-bit
 * program can use either nlist() or nlist64() to read either XCOFF32
 * or XCOFF64 object files." — the BSD reader shape. The caller's
 * array is NULL-n_name-terminated (measured from IBM's prologue: it
 * loads each entry's n_name and branches out on NULL); per the BSD
 * convention some callers terminate with an empty name instead, so
 * the walk also stops at an empty n_name (Task-6 review minor). Each
 * named entry is looked up in the file's symbol table and filled;
 * _n_name is the caller's (never modified).
 *
 * XCOFF layout facts — measured on an aixkit-built XCOFF64 object
 * (decoded field-for-field against aix-nm's output; the report records
 * the cross-check) and matching binutils' open format headers
 * (rs6k64.h for XCOFF64, rs6000.h for XCOFF32):
 * - XCOFF64 file header (24 bytes): magic 0x01f7 (also 0x01ef, the
 *   Aix 4.3 64-bit magic) at +0; nscns at +2; f_symptr u64 at +8;
 *   f_opthdr at +16; f_flags at +18; f_nsyms u32 at +20. XCOFF32
 *   (20 bytes): magic 0x01df/0x01d8/0x01dd at +0; f_symptr u32 at
 *   +8; f_nsyms u32 at +12. In both, f_nsyms counts the primary AND
 *   auxiliary entries (measured: 3 primaries + 1 aux = 4).
 * - Symbol entries, 18 bytes in both formats (SYMESZ=18):
 *   XCOFF64: value u64 at +0; the name is ALWAYS a string-table
 *   offset u32 at +8 (XCOFF64 forces names into the string table);
 *   scnum i16 at +12; type u16 at +14 ("type and derived type");
 *   sclass u8 at +16; numaux u8 at +17.
 *   XCOFF32: the name is the 8-byte union at +0 — inline (NUL-padded)
 *   when its first word is nonzero, else a string-table offset u32 at
 *   +4; value u32 at +8; scnum i16 at +12; type u16 at +14; sclass
 *   u8 at +16; numaux u8 at +17.
 * - The string table follows the symbol table: a u32 size (including
 *   itself) then the NUL-terminated strings; name offsets are relative
 *   to the size field (measured).
 * - Auxiliary entries (numaux of them, 18 bytes each) follow their
 *   primary entry and are skipped while walking.
 *
 * *(assumed)* — the parts the header and the format facts do not
 * pin, each documented and pinned by tests/aixemu/progs/m3wave4.c:
 * - A name in the caller's array with no matching symbol: the entry
 *   is zeroed (value/scnum/type/sclass/numaux) — BSD-style; AIX's
 *   exact behaviour is unrecorded.
 * - The first matching symbol wins (duplicates in one table).
 * - File-header magics outside the sets above: -1 with EINVAL. A
 *   short read (truncated file): -1 with EIO. NULL arguments: -1 with
 *   EINVAL. The return is 0 on success.
 * - The reader works on plain files via open/read/lseek (the plan's
 *   "existing file calls"); no section headers are read (the symtab
 *   and strtab are located by the file header alone).
 */
#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Hand-declared per <nlist.h> (AIX 7.2, private reference; see header). */
struct nlist64 {
	union {
		char *_n_name;
	} _n;
	long long n_value;
	short n_scnum;
	union {
		unsigned short _n_type;
	} _n_tylc;
	char n_sclass;
	char n_numaux;
};

int nlist64(const char *, struct nlist64 *);

#define NLIST64_SYMENT 18

static unsigned be16(const unsigned char *p)
{
	return ((unsigned)p[0] << 8) | p[1];
}
static unsigned be32(const unsigned char *p)
{
	return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) |
	       ((unsigned)p[2] << 8) | p[3];
}
static unsigned long long be64(const unsigned char *p)
{
	return ((unsigned long long)be32(p) << 32) | be32(p + 4);
}

/* Read exactly n bytes; 0 on success, -1 on a short read or error. */
static int rd(int fd, void *buf, size_t n)
{
	size_t got = 0;
	while (got < n) {
		ssize_t r = read(fd, (char *)buf + got, n - got);
		if (r <= 0) {
			if (r < 0)
				return -1;
			errno = EIO; /* truncated file */
			return -1;
		}
		got += (size_t)r;
	}
	return 0;
}

/* Resolve symbol entry sy's name into nb (bounded); 0 when the entry
 * carries no usable name. XCOFF64: the string-table offset at +8.
 * XCOFF32: the 8-byte union at +0 — inline when its first word is
 * nonzero, else the string-table offset at +4. */
static const char *nlist64_name(int is64, const unsigned char *sy,
    unsigned long strsize, const unsigned char *strtab, char *nb, size_t nbsz)
{
	unsigned off;
	const char *p;
	if (is64) {
		off = be32(sy + 8);
		if (!strtab || off >= strsize)
			return 0;
		p = (const char *)strtab + off;
	} else if (be32(sy) == 0) {
		off = be32(sy + 4);
		if (!strtab || off >= strsize)
			return 0;
		p = (const char *)strtab + off;
	} else {
		size_t i = 0;
		while (i < 8 && sy[i] && i + 1 < nbsz) {
			nb[i] = (char)sy[i];
			i++;
		}
		nb[i < nbsz ? i : nbsz - 1] = 0;
		return nb;
	}
	size_t i = 0;
	while (off + i < strsize && p[i] && i + 1 < nbsz) {
		nb[i] = p[i];
		i++;
	}
	nb[i < nbsz ? i : nbsz - 1] = 0;
	return nb;
}

int nlist64(const char *file, struct nlist64 *nl)
{
	if (!file || !nl) {
		errno = EINVAL;
		return -1;
	}
	int fd = open(file, O_RDONLY);
	if (fd < 0)
		return -1; /* errno from open */
	unsigned char hdr[24];
	if (rd(fd, hdr, sizeof hdr) != 0)
		goto bad;
	unsigned magic = be16(hdr);
	int is64;
	unsigned long long symptr;
	unsigned long nsyms;
	if (magic == 0x01f7 || magic == 0x01ef) { /* XCOFF64 */
		is64 = 1;
		symptr = be64(hdr + 8);
		nsyms = be32(hdr + 20);
	} else if (magic == 0x01df || magic == 0x01d8 || magic == 0x01dd) {
		is64 = 0; /* XCOFF32 */
		symptr = be32(hdr + 8);
		nsyms = be32(hdr + 12);
	} else {
		errno = EINVAL;
		goto bad;
	}
	unsigned char *symtab = 0, *strtab = 0;
	int rc = -1;
	if (lseek(fd, (off_t)symptr, SEEK_SET) == (off_t)-1)
		goto out;
	size_t symbytes = (size_t)nsyms * NLIST64_SYMENT;
	if (symbytes) {
		symtab = malloc(symbytes);
		if (!symtab || rd(fd, symtab, symbytes) != 0)
			goto out;
	}
	/* the string table follows the symtab: u32 size (incl. itself) */
	unsigned char sz[4];
	if (rd(fd, sz, sizeof sz) != 0)
		goto out;
	unsigned long strsize = be32(sz);
	if (strsize > 4) {
		strtab = malloc(strsize);
		if (!strtab)
			goto out;
		/* the size field itself: keep it (offsets are relative to
		 * it) — read the whole table, size field included */
		if (lseek(fd, (off_t)(symptr + symbytes), SEEK_SET) == (off_t)-1)
			goto out;
		if (rd(fd, strtab, strsize) != 0)
			goto out;
	}
	/* walk the caller's array until a NULL OR empty name — the BSD
	 * nlist convention: some callers terminate with an empty-name
	 * entry, and without the guard such a caller overruns the array
	 * (Task-6 review minor); a linear scan per name (the debugger's
	 * use is a handful of names per call) */
	for (struct nlist64 *q = nl; q->_n._n_name && *q->_n._n_name; q++) {
		q->n_value = 0;
		q->n_scnum = 0;
		q->_n_tylc._n_type = 0;
		q->n_sclass = 0;
		q->n_numaux = 0;
		char nb[256]; /* long (mangled) names truncate — bounded lookup */
		for (unsigned long e = 0; e + 1 <= nsyms; ) {
			const unsigned char *sy = symtab + (size_t)e * NLIST64_SYMENT;
			const char *name = nlist64_name(is64, sy, strsize, strtab,
			    nb, sizeof nb);
			if (name && !strcmp(name, q->_n._n_name)) {
				q->n_value = is64 ? (long long)be64(sy)
				                  : (long long)be32(sy + 8);
				q->n_scnum = (short)be16(sy + 12);
				q->_n_tylc._n_type = (unsigned short)be16(sy + 14);
				q->n_sclass = (char)sy[16];
				q->n_numaux = (char)sy[17];
				break;
			}
			unsigned long aux = sy[17];
			e += 1 + aux;
			if (e > nsyms) /* corrupt table: stop at the end */
				e = nsyms;
		}
	}
	rc = 0;
out:
	free(symtab);
	free(strtab);
	close(fd);
	return rc;
bad:
	close(fd);
	return -1;
}
