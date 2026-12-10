/* m3wave4: wave 4 exports — the ntoa family, nlist64, the singleton
 * stubs (missing-exports plan, Task 5).
 *
 * Purpose: the three address-to-string converters (imported by
 * kdb_64), nlist64 (the XCOFF symbol-table reader; imported by kdb_64
 * and 5 libpthreads members), and the twelve singleton stubs (cron's
 * kleenup/clrlock/ttylock/ttylocked, wlmd's naccept/setpri, chfs64's
 * getvfsbyname/getvfsbytype/fshlpr_perror/invalid_reference/quotagroup,
 * crontab's putpfileattr — usage analysis §2 #57-77).
 *
 * Contracts (all hand-declared: the open sysroot headers do not carry
 * any of these names):
 * - inet_ntop6_zone/link_ntoa/iso_ntoa: prototypes per AIX 7.2's
 *   arpa/inet.h, net/if_dl.h and netiso/iso.h (private reference).
 *   The IBM inet_ntop6_zone disassembly (vm-ref libc) fixes its
 *   mapping: inet_ntop(AF_INET6=24, addr+8, ...) plus "%" + the
 *   decimal sin6_scope_id (the u32 at +24) when nonzero — the AIX
 *   sockaddr_in6 layout (build sysroot) confirms sin6_addr at +8 and
 *   sin6_scope_id at +24. link_ntoa/iso_ntoa's IBM formatters are
 *   table-driven and not reconstructable here; OURS is *(assumed)*:
 *   colon-separated lowercase hex of the link address (the ':' is the
 *   separator IBM's formatter stores) and contiguous lowercase hex of
 *   the ISO address bytes. This probe pins ours.
 * - nlist64: per <nlist.h> (private reference): struct nlist64
 *   {union{char *_n_name}, long long n_value, short n_scnum,
 *   union{unsigned short _n_type}, char n_sclass, char n_numaux} and
 *   nlist64(const char *file, struct nlist64 *nl) — the BSD reader:
 *   the caller's NULL-n_name-terminated array is looked up in the
 *   file's XCOFF symbol table (32- or 64-bit; the header says a
 *   64-bit program reads either with either reader). The XCOFF layout
 *   facts are measured (aixkit-built XCOFF64 decoded field-for-field
 *   against aix-nm) and match binutils' rs6k64.h/rs6000.h:
 *   XCOFF64 filehdr (24B): symptr u64@+8, nsyms u32@+20 (nsyms counts
 *   primary AND aux entries); syment 18B: value u64@+0, name offset
 *   u32@+8 (always via the string table), scnum i16@+12, type u16@+14,
 *   sclass u8@+16, numaux u8@+17; the string table follows the symtab
 *   (u32 size incl. itself; offsets relative to the size field).
 *   XCOFF32: filehdr 20B (symptr u32@+8, nsyms u32@+12); syment 18B:
 *   name[8]@+0 (inline when the first word is nonzero, else the u32
 *   string offset at +4), value u32@+8, scnum i16@+12, type u16@+14,
 *   sclass@+16, numaux@+17.
 * - The stubs: ENOSYS (-1 / ENOSYS; NULL for the pointer-returning
 *   getvfs* pair) per TODO #4, except quotagroup — measured in IBM's
 *   libc as a char* data export pointing at "system" (quota_common.h:
 *   extern char *quotagroup), pinned here.
 *
 * The nlist64 checks run against SYNTHETIC XCOFF files this probe
 * writes itself (an XCOFF64 and an XCOFF32 fixture with known values,
 * one aux entry, an inline and a string-table name) — self-contained,
 * no compiler needed at run time; the same format was validated
 * during development against a real aixkit-built object (the report
 * records the cross-check with aix-nm).
 *
 * Build and run (link the archive directly, as for the m3wave1 probe):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/m3wave4.c \
 *       -o /tmp/m3wave4 build/libc/libc.a
 *   AIXEMU_LIB=build/libc timeout 30 aixemu/aixemu /tmp/m3wave4
 * RED before the wave-4 files: the -nostdlib link fails — the sysroot's
 * link-only stub libc.a masks the gap under the default link, so add
 * -nostdlib:
 *   build/aixkit/bin/aix-cc -O1 -nostdlib tests/aixemu/progs/m3wave4.c \
 *       build/sysroot/usr/lib/crt0_64.o build/libc/libc.a \
 *       build/sysroot/usr/lib/libgcc.a -o /tmp/m3wave4
 *   -> undefined reference to `.iso_ntoa', `.link_ntoa',
 *      `.inet_ntop6_zone', `.nlist64', ... (the 16 names)
 * and the stub-linked binary fails to load under AIXEMU_LIB=build/libc:
 *   "iso_ntoa not exported by libc.a(shr_64.o)" (and the other 15).
 */
#include <errno.h>
#include <netinet/in.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>

/* ---- ntoa: hand-declared per the AIX 7.2 private headers ---- */
struct sockaddr_dl { /* per net/if_dl.h; sdl_data minimum 120 in AIX */
	unsigned char sdl_len;
	unsigned char sdl_family;
	unsigned short sdl_index;
	unsigned char sdl_type;
	unsigned char sdl_nlen;
	unsigned char sdl_alen;
	unsigned char sdl_slen;
	char sdl_data[128];
};
struct iso_addr { /* per netiso/iso.h */
	unsigned char isoa_len;
	char isoa_genaddr[20];
};
char *iso_ntoa(struct iso_addr *);
char *link_ntoa(const struct sockaddr_dl *);
const char *inet_ntop6_zone(const void *, char *, size_t);

/* ---- nlist64: per <nlist.h> (private reference) ---- */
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

/* ---- the singleton stubs ----
 * putpfileattr: guess-free void form / assumed signature — the
 * Task-6 ruling (usersec.h's K&R form leaves the argument list
 * unspecified; the 4-arg reading is unverified). */
struct vfs_ent;
int kleenup(void);
int putpfileattr(void);
struct vfs_ent *getvfsbyname(char *);
struct vfs_ent *getvfsbytype(int);
int fshlpr_perror(void);
int invalid_reference(void);
extern char *quotagroup;
int naccept(int, caddr_t, int *);
int setpri(pid_t, int);
int clrlock(void);
int ttylock(void);
int ttylocked(void);

static int fails;
static void chk(int ok, const char *what)
{
	if (!ok) {
		printf("FAIL %s\n", what);
		fails++;
	}
}

static void chk_enosys(int rc, const char *what)
{
	chk(rc == -1 && errno == ENOSYS, what);
}

/* ---- synthetic XCOFF fixtures ---- */

#define X64 "/tmp/m3wave4.x64"
#define X32 "/tmp/m3wave4.x32"

static void w1(FILE *f, unsigned v) { fputc(v, f); }
static void w2(FILE *f, unsigned v) { w1(f, v >> 8); w1(f, v); }
static void w4(FILE *f, unsigned long v)
{ w2(f, v >> 16); w2(f, v & 0xffff); }
static void w8(FILE *f, unsigned long v)
{ w4(f, v >> 32); w4(f, v & 0xffffffffUL); }

/* A synthetic XCOFF64: one section header (never read by nlist64),
 * three symbols (alpha 0x1000 with one aux entry, beta 0x2000,
 * gamma 0x3000), string table after the symtab. nsyms counts the
 * aux entry: 4. */
static void write_x64(void)
{
	FILE *f = fopen(X64, "w");
	if (!f) return;
	unsigned char z[72] = {0};
	/* filehdr: magic, nscns, timdat, symptr(8), opthdr, flags, nsyms */
	w2(f, 0x01f7); w2(f, 1); w4(f, 0); w8(f, 24 + 72); w2(f, 0); w2(f, 0);
	w4(f, 4); /* nsyms: 3 primaries + 1 aux */
	fwrite(z, 1, 72, f); /* the fake section header */
	/* symtab entries: value(8), nameoff(4), scnum(2), type(2), sclass, numaux */
	w8(f, 0x1000); w4(f, 4); w2(f, 1); w2(f, 0); w1(f, 2); w1(f, 1); /* alpha */
	fwrite(z, 1, 18, f);                                                /* its aux */
	w8(f, 0x2000); w4(f, 10); w2(f, 1); w2(f, 0); w1(f, 2); w1(f, 0); /* beta */
	w8(f, 0x3000); w4(f, 15); w2(f, 2); w2(f, 0x10); w1(f, 3); w1(f, 0); /* gamma */
	/* string table: u32 size (incl. itself), then the strings */
	w4(f, 4 + 6 + 5 + 6);
	fwrite("alpha\0beta\0gamma\0", 1, 17, f);
	fclose(f);
}

/* A synthetic XCOFF32: magic 0x01df, 20-byte filehdr (symptr u32@+8,
 * nsyms u32@+12), syments with an inline name (alpha), a string-table
 * name (beta) and an inline name (gamma). nsyms = 3 (no aux). */
static void write_x32(void)
{
	FILE *f = fopen(X32, "w");
	if (!f) return;
	unsigned char z[72] = {0};
	w2(f, 0x01df); w2(f, 1); w4(f, 0); w4(f, 20 + 72);
	w4(f, 3); /* nsyms at +12 (XCOFF32 layout) */
	w2(f, 0); w2(f, 0); /* opthdr, flags */
	fwrite(z, 1, 72, f);
	/* syment: name[8] (inline or zeroes+offset), value(4), scnum(2),
	 * type(2), sclass, numaux */
	fwrite("alpha\0\0\0", 1, 8, f); w4(f, 0x1111); w2(f, 1); w2(f, 0); w1(f, 2); w1(f, 0);
	w4(f, 0); w4(f, 4); w4(f, 0x2222); w2(f, 2); w2(f, 0); w1(f, 3); w1(f, 0); /* beta via strtab@4 */
	fwrite("gamma\0\0\0\0", 1, 8, f); w4(f, 0x3333); w2(f, 1); w2(f, 0); w1(f, 2); w1(f, 0);
	w4(f, 4 + 5);
	fwrite("beta\0", 1, 5, f);
	fclose(f);
}

/* An XCOFF32 that ends right after its symbol table (no string table:
 * the format allows omitting an unused one). One inline-name symbol
 * (alpha); with strref, a second symbol names string-table offset 4,
 * which the absent table cannot satisfy (a truncated file). */
#define X32N "/tmp/m3wave4.x32n"
static void write_x32_nostr(int strref)
{
	FILE *f = fopen(X32N, "w");
	if (!f) return;
	w2(f, 0x01df); w2(f, 0); w4(f, 0); w4(f, 20);
	w4(f, strref ? 2 : 1); w2(f, 0); w2(f, 0);
	fwrite("alpha\0\0\0", 1, 8, f); w4(f, 0x1111); w2(f, 1); w2(f, 0); w1(f, 2); w1(f, 0);
	if (strref) {
		w4(f, 0); w4(f, 4); w4(f, 0x2222); w2(f, 1); w2(f, 0); w1(f, 2); w1(f, 0);
	}
	fclose(f);
}

/* An XCOFF64 whose one symbol has a 300-character name (299 'a' then
 * 'b'): lookups must compare the whole name, not a bounded prefix. */
#define X64L "/tmp/m3wave4.x64l"
static char longname[301];
static void write_x64_long(void)
{
	FILE *f = fopen(X64L, "w");
	if (!f) return;
	memset(longname, 'a', 299);
	longname[299] = 'b';
	longname[300] = 0;
	w2(f, 0x01f7); w2(f, 0); w4(f, 0); w8(f, 24); w2(f, 0); w2(f, 0);
	w4(f, 1);
	w8(f, 0x4000); w4(f, 4); w2(f, 1); w2(f, 0); w1(f, 2); w1(f, 0);
	w4(f, 4 + 301);
	fwrite(longname, 1, 301, f);
	fclose(f);
}

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);

	/* ---- inet_ntop6_zone ---- */
	struct sockaddr_in6 sa;
	char buf[64];
	memset(&sa, 0, sizeof sa);
	sa.sin6_family = AF_INET6;
	/* fe80::1 */
	sa.sin6_addr.s6_addr[0] = 0xfe80 >> 8; sa.sin6_addr.s6_addr[1] = 0xfe80 & 0xff;
	sa.sin6_addr.s6_addr[15] = 1;
	sa.sin6_scope_id = 0;
	chk(inet_ntop6_zone(&sa, buf, sizeof buf)
	    && !strcmp(buf, "fe80::1"), "inet_ntop6_zone: fe80::1, no zone");
	sa.sin6_scope_id = 5;
	chk(inet_ntop6_zone(&sa, buf, sizeof buf)
	    && !strcmp(buf, "fe80::1%5"), "inet_ntop6_zone: zone appended");
	/* 2001:db8::1 */
	sa.sin6_addr.s6_addr[0] = 0x20; sa.sin6_addr.s6_addr[1] = 0x01;
	sa.sin6_addr.s6_addr[2] = 0x0d; sa.sin6_addr.s6_addr[3] = 0xb8;
	sa.sin6_addr.s6_addr[15] = 0; sa.sin6_addr.s6_addr[15] = 1;
	sa.sin6_scope_id = 0;
	chk(inet_ntop6_zone(&sa, buf, sizeof buf)
	    && !strcmp(buf, "2001:db8::1"), "inet_ntop6_zone: 2001:db8::1");
	chk(inet_ntop6_zone(0, buf, sizeof buf) == 0, "inet_ntop6_zone(NULL) == NULL");

	/* ---- link_ntoa ---- */
	struct sockaddr_dl sdl;
	memset(&sdl, 0, sizeof sdl);
	sdl.sdl_len = 8 + 2 + 6;
	sdl.sdl_family = 1; /* AF_UNSPEC-ish; the format ignores family */
	sdl.sdl_nlen = 2;
	sdl.sdl_alen = 6;
	sdl.sdl_data[0] = 'e'; sdl.sdl_data[1] = 't'; /* the interface name */
	const unsigned char ll[6] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55};
	memcpy(sdl.sdl_data + sdl.sdl_nlen, ll, 6);
	char *s = link_ntoa(&sdl);
	chk(s && !strcmp(s, "00:11:22:33:44:55"), "link_ntoa: colon hex after the name");
	sdl.sdl_alen = 0;
	chk(link_ntoa(&sdl) && !strcmp(link_ntoa(&sdl), ""), "link_ntoa: empty address");
	chk(link_ntoa(0) == 0, "link_ntoa(NULL) == NULL");

	/* ---- iso_ntoa ---- */
	struct iso_addr iso;
	memset(&iso, 0, sizeof iso);
	iso.isoa_len = 4;
	iso.isoa_genaddr[0] = 0x01; iso.isoa_genaddr[1] = 0x02;
	iso.isoa_genaddr[2] = (char)0xab; iso.isoa_genaddr[3] = (char)0xcd;
	s = iso_ntoa(&iso);
	chk(s && !strcmp(s, "0102abcd"), "iso_ntoa: contiguous lowercase hex");
	iso.isoa_len = 0;
	chk(iso_ntoa(&iso) && !strcmp(iso_ntoa(&iso), ""), "iso_ntoa: empty address");
	chk(iso_ntoa(0) == 0, "iso_ntoa(NULL) == NULL");

	/* ---- nlist64: XCOFF64 fixture ---- */
	write_x64();
	struct nlist64 nl[6];
	memset(nl, 0, sizeof nl);
	nl[0]._n._n_name = "alpha";
	nl[1]._n._n_name = "beta";
	nl[2]._n._n_name = "gamma";
	nl[3]._n._n_name = "nosuch";
	nl[4]._n._n_name = 0; /* terminator: must stay untouched */
	nl[4].n_value = -12345;
	errno = 0;
	chk(nlist64(X64, nl) == 0, "nlist64(XCOFF64) == 0");
	chk(nl[0].n_value == 0x1000 && nl[0].n_scnum == 1 && nl[0].n_sclass == 2
	    && nl[0].n_numaux == 1 && nl[0]._n_tylc._n_type == 0,
	    "nlist64: alpha filled (with its aux count)");
	chk(nl[1].n_value == 0x2000 && nl[1].n_scnum == 1 && nl[1].n_sclass == 2,
	    "nlist64: beta filled");
	chk(nl[2].n_value == 0x3000 && nl[2].n_scnum == 2 && nl[2].n_sclass == 3
	    && nl[2]._n_tylc._n_type == 0x10, "nlist64: gamma filled (type/sclass)");
	chk(nl[3].n_value == 0 && nl[3].n_scnum == 0 && nl[3].n_sclass == 0,
	    "nlist64: unknown name zeroed");
	chk(nl[4].n_value == -12345, "nlist64: NULL-name entry untouched");
	/* empty-name termination (the BSD nlist convention — Task 6
	 * minor): the walk stops at an empty-name entry too */
	nl[0]._n._n_name = "alpha";
	nl[1]._n._n_name = "";       /* the empty-name terminator */
	nl[2]._n._n_name = "beta";   /* must stay untouched */
	nl[2].n_value = -54321;
	chk(nlist64(X64, nl) == 0 && nl[0].n_value == 0x1000,
	    "nlist64: alpha found before the empty-name terminator");
	chk(nl[2].n_value == -54321, "nlist64: walk stops at the empty-name entry");
	chk(nlist64(0, nl) == -1 && errno != 0, "nlist64(NULL file) == -1");
	chk(nlist64("/tmp/m3wave4-nosuch", nl) == -1, "nlist64(missing file) == -1");

	/* ---- nlist64: XCOFF32 fixture ---- */
	write_x32();
	memset(nl, 0, sizeof nl);
	nl[0]._n._n_name = "alpha"; /* inline name in the file */
	nl[1]._n._n_name = "beta";  /* string-table name */
	nl[2]._n._n_name = "gamma";
	chk(nlist64(X32, nl) == 0, "nlist64(XCOFF32) == 0");
	chk(nl[0].n_value == 0x1111 && nl[0].n_scnum == 1 && nl[0].n_sclass == 2,
	    "nlist64: X32 inline-name symbol");
	chk(nl[1].n_value == 0x2222 && nl[1].n_scnum == 2 && nl[1].n_sclass == 3,
	    "nlist64: X32 string-table-name symbol");
	chk(nl[2].n_value == 0x3333, "nlist64: X32 gamma");

	/* ---- nlist64: XCOFF32 without a string table ---- */
	write_x32_nostr(0);
	memset(nl, 0, sizeof nl);
	nl[0]._n._n_name = "alpha";
	chk(nlist64(X32N, nl) == 0 && nl[0].n_value == 0x1111,
	    "nlist64: X32 with no string table, inline names only");
	write_x32_nostr(1);
	memset(nl, 0, sizeof nl);
	nl[0]._n._n_name = "alpha";
	errno = 0;
	chk(nlist64(X32N, nl) == -1 && errno == EIO,
	    "nlist64: X32 naming an absent string table == -1/EIO");

	/* ---- nlist64: full-name comparison ---- */
	write_x64_long();
	char prefix[256];
	memset(prefix, 'a', 255);
	prefix[255] = 0;
	memset(nl, 0, sizeof nl);
	nl[0]._n._n_name = longname;
	nl[1]._n._n_name = prefix;
	chk(nlist64(X64L, nl) == 0 && nl[0].n_value == 0x4000,
	    "nlist64: a 300-character name matches in full");
	chk(nl[1].n_value == 0, "nlist64: a name's prefix does not match");

	/* ---- the singleton stubs ---- */
	errno = 0; chk_enosys(kleenup(), "kleenup ENOSYS");
	errno = 0; chk_enosys(putpfileattr(), "putpfileattr ENOSYS");
	errno = 0;
	chk(getvfsbyname("x") == 0 && errno == ENOSYS, "getvfsbyname NULL/ENOSYS");
	errno = 0;
	chk(getvfsbytype(0) == 0 && errno == ENOSYS, "getvfsbytype NULL/ENOSYS");
	errno = 0; chk_enosys(fshlpr_perror(), "fshlpr_perror ENOSYS");
	errno = 0; chk_enosys(invalid_reference(), "invalid_reference ENOSYS");
	errno = 0; chk_enosys(naccept(0, 0, 0), "naccept ENOSYS");
	errno = 0; chk_enosys(setpri(0, 0), "setpri ENOSYS");
	errno = 0; chk_enosys(clrlock(), "clrlock ENOSYS");
	errno = 0; chk_enosys(ttylock(), "ttylock ENOSYS");
	errno = 0; chk_enosys(ttylocked(), "ttylocked ENOSYS");
	chk(quotagroup && !strcmp(quotagroup, "system"),
	    "quotagroup is the measured \"system\" default");

	if (fails) {
		printf("FAIL m3wave4 (%d)\n", fails);
		return 1;
	}
	printf("OK m3wave4\n");
	return 0;
}
