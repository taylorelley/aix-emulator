/* kmodload: probe for the aixlibc mini-loader core (the private
 * __aix_loader_* interface; docs/abi/aixlibc.md § Loader interface).
 *
 * Purpose: exercise the core before the public dlopen/load API exists
 * (Task 2 wraps these): open "path[/archive.a](member)" specs, resolve
 * exported symbols, read the module data base / ld_info-style record,
 * call into the loaded module (constructor side effect visible), and
 * walk the error paths the AIX oracle pins down (kloader-dl, VM):
 * ENOENT for a missing file/member, EACCES for a non-archive or a
 * directory, EINVAL for bogus handles.
 *
 * The core is aixlibc's own (not the system loader's -- both routes
 * were rejected by probe evidence; see docs/abi/aixlibc.md § Loader
 * interface, Ruling). Prototypes mirror libc/src/aix/loader.h:
 *   long __aix_loader_open(const char *spec, void **img_out);
 *   void *__aix_loader_sym(long handle, const char *name);
 *   int __aix_loader_info(long handle, char *buf);
 *   int __aix_loader_close(long handle);
 *   long __aix_loader_data_base(long handle);
 * Hand-declared here (the probe cannot include the internal header);
 * the private names come from libc/private.exports.
 *
 * This file has a second role: compiled -DKMOD_MODULE it is the test
 * module's source -- a constructor-only member (kmod_flag() reads the
 * constructor's side effect, no imports, so the call needs no
 * cross-module binding). Built into build/runtime/libkmodmod.a by the
 * recipe below. -O0 is required: clang drops unused static constructors
 * at -O1+ (observed 2026-12-09 with the kit's clang; the -O2
 * libgreet.a(shr_64.o) therefore carries NO __rtinit entry).
 *
 * Build (from the repo root, after libc/build.sh and
 * tests/runtime/build.sh):
 *   kit=build/aixkit/bin
 *   $kit/aix-cc -O0 -shared -DKMOD_MODULE tests/aixemu/progs/kmodload.c \
 *       -o build/runtime/shr_64.o
 *   ( cd build/runtime && ../../$kit/aix-ar rc libkmodmod.a shr_64.o \
 *       && rm -f shr_64.o )
 *   $kit/aix-cc -O1 tests/aixemu/progs/kmodload.c -o build/runtime/kmodload \
 *       -Lbuild/libc        # -lc must find OUR libc.a (private exports)
 * The probe builds its own crafted fixtures at startup (from
 * libkmodmod.a / libgreet.a, written into the cwd): see make_fixtures.
 * Run under aixemu (from build/runtime):
 *   AIXEMU_LIB=../libc:. ../../aixemu/aixemu ./kmodload
 * RED state (before the core exists): the probe link fails with
 * "Undefined: .__aix_loader_open" -- the private symbols are absent.
 */
#ifdef KMOD_MODULE

int kmod_init_seen;
__attribute__((constructor)) static void kmod_init(void) { kmod_init_seen = 42; }
int kmod_flag(void) { return kmod_init_seen; }

#else

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

long __aix_loader_open(const char *spec, void **img_out);
void *__aix_loader_sym(long handle, const char *name);
int __aix_loader_info(long handle, char *buf);
int __aix_loader_close(long handle);
long __aix_loader_data_base(long handle);

/* ld_info-compatible prefix (sysroot/include-aix/sys/ldr.h: 48-byte
 * prefix, filename at 48); the caller's buffer adds the filename. */
struct kmod_info {
	unsigned int next;
	unsigned int flags;
	int fd;
	void *textorg;
	unsigned long textsize;
	void *dataorg;
	unsigned long datasize;
	char filename[1];
};

static int ncheck, nfail;

/* ---- crafted fixtures (built at startup from the test archives) ----
 * libx.a: libkmodmod.a with the member's first loader-reloc type byte
 * set to 0x05 (unsupported): the module parses and maps, but its
 * relocation fails, so it stays in the open's module tree marked broken
 * with its __rtinit slots unrelocated (link-time vaddrs).
 * libparent.a: libgreet.a with the import base "libc.a" rewritten to
 * "libx.a" (both 6 chars + NUL: the replacement must fit the slot
 * exactly, or it corrupts the following string): opening it pulls
 * libx.a(shr_64.o) in as a dependency -- the open succeeds (failed
 * deps are tolerated), and close must not run the broken module's fini
 * entries. */
static unsigned long kdec(const unsigned char *p, int n)
{
	unsigned long v = 0;
	for (int i = 0; i < n && p[i] >= '0' && p[i] <= '9'; i++)
		v = v * 10 + (p[i] - '0');
	return v;
}
static unsigned long kbe64(const unsigned char *p)
{
	unsigned long v = 0;
	for (int i = 0; i < 8; i++)
		v = v << 8 | p[i];
	return v;
}
static unsigned char *kmember(const unsigned char *ar, unsigned long n,
			      const char *name, unsigned long *msize)
{
	if (n < 128 || memcmp(ar, "<bigaf>\n", 8))
		return 0;
	unsigned long off = kdec(ar + 68, 20), last = kdec(ar + 88, 20);
	while (off && off + 112 < n) {
		unsigned long ml = kdec(ar + off, 20), next = kdec(ar + off + 20, 20);
		unsigned long nl = kdec(ar + off + 108, 4);
		if (nl == strlen(name) && !memcmp(ar + off + 112, name, nl)) {
			unsigned long d = off + 112 + nl + (nl & 1) + 2;
			if (d + ml > n)
				return 0;
			*msize = ml;
			return (unsigned char *)ar + d;
		}
		if (off == last)
			break;
		off = next;
	}
	return 0;
}
/* The loader section of the XCOFF member at mo (size msize), or 0. */
static unsigned char *kloader(const unsigned char *mo, unsigned long msize)
{
	if (msize < 24)
		return 0;
	unsigned int nscns = mo[2] << 8 | mo[3];
	unsigned int opthdr = mo[16] << 8 | mo[17];
	if (msize < 24 + opthdr + 72UL * nscns)
		return 0;
	const unsigned char *sc = mo + 24 + opthdr;
	for (unsigned int i = 0; i < nscns; i++) {
		const unsigned char *s = sc + 72 * i;
		unsigned int flags = (s[64] << 24 | s[65] << 16 | s[66] << 8 | s[67]) & 0xffff;
		if (flags == 0x1000)
			return (unsigned char *)mo + kbe64(s + 32);
	}
	return 0;
}
static unsigned char *kread(const char *path, unsigned long *n)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return 0;
	fseek(f, 0, SEEK_END);
	long sz = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (sz <= 0) {
		fclose(f);
		return 0;
	}
	unsigned char *b = malloc(sz);
	if (!b || fread(b, 1, sz, f) != (size_t)sz) {
		fclose(f);
		free(b);
		return 0;
	}
	fclose(f);
	*n = sz;
	return b;
}
static int kwrite(const char *path, const unsigned char *b, unsigned long n)
{
	FILE *f = fopen(path, "wb");
	if (!f)
		return 0;
	fwrite(b, 1, n, f);
	fclose(f);
	return 1;
}
static int make_fixtures(void)
{
	unsigned long n, ms;
	int ok = 0;
	/* libbad.a: corrupt the first loader-reloc type byte. */
	unsigned char *a = kread("./libkmodmod.a", &n);
	if (a) {
		unsigned char *mo = kmember(a, n, "shr_64.o", &ms);
		unsigned char *ld = mo ? kloader(mo, ms) : 0;
		if (ld) {
			unsigned char *r = ld + kbe64(ld + 48);  /* first reloc */
			r[9] = 5;                                /* r_type: unsupported */
			ok = kwrite("./libx.a", a, n);
		}
		free(a);
	}
	/* libparent.a: rewrite the import base "libc.a" -> "libx.a". */
	unsigned char *g = kread("./libgreet.a", &n);
	if (g) {
		unsigned char *mo = kmember(g, n, "shr_64.o", &ms);
		unsigned char *p = 0;
		if (mo)
			for (unsigned char *q = mo; q + 7 <= g + n; q++)
				if (!memcmp(q, "libc.a", 6) && q[6] == 0) {
					p = q;
					break;
				}
		if (p) {
			memcpy(p, "libx.a", 7);   /* 6 chars + NUL: fits the slot */
			ok = kwrite("./libparent.a", g, n) && ok;
		}
		free(g);
	}
	return ok;
}

static void ck(int ok, const char *fmt, ...)
{
	va_list ap;
	ncheck++;
	if (!ok)
		nfail++;
	fputs(ok ? "OK " : "FAIL ", stdout);
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	putchar('\n');
}

int main(int argc, char **argv)
{
	setvbuf(stdout, 0, _IONBF, 0);
	/* Defaults: the archives in the current directory (run from
	 * build/runtime, as in the header). */
	const char *greet = argc > 1 ? argv[1] : "./libgreet.a(shr_64.o)";
	const char *kmod = argc > 2 ? argv[2] : "./libkmodmod.a(shr_64.o)";

	/* ---- 1. open: handle model, image out ---- */
	void *img = (void *)0xdeadbeef;
	long h = __aix_loader_open(greet, &img);
	long e = errno;
	ck(h > 0 && h < 1024, "open(%s): h=%ld errno=%ld (small-int handle)", greet, h, e);
	ck(img != 0 && img != (void *)0xdeadbeef, "img_out: %p (mapped member image)", img);
	if (h <= 0)
		return 1;
	long h2 = __aix_loader_open(greet, &img);
	ck(h2 > 0 && h2 != h, "open again: h2=%ld (new handle per call, h=%ld)", h2, h);

	/* ---- 2. symbols ---- */
	void *greetf = __aix_loader_sym(h, "greet");
	void *cnt = __aix_loader_sym(h, "greet_count");
	void *miss = __aix_loader_sym(h, "kmod_nosuch_symbol");
	ck(greetf != 0, "sym(h, \"greet\"): %p (function descriptor)", greetf);
	ck(cnt != 0, "sym(h, \"greet_count\"): %p (data export)", cnt);
	ck(miss == 0, "sym(h, missing): %p", miss);

	/* ---- 3. data base + ld_info-style record ---- */
	long db = __aix_loader_data_base(h);
	char buf[sizeof(struct kmod_info) + 64];
	memset(buf, 0, sizeof buf);
	int ir = __aix_loader_info(h, buf);
	struct kmod_info *li = (struct kmod_info *)buf;
	ck(db != 0, "data_base(h): %lx (module DATA base; load()'s return)", db);
	ck(ir == 0, "info(h): r=%d", ir);
	ck(li->dataorg == (void *)db, "info dataorg=%p == data_base %lx", li->dataorg, db);
	ck(li->textorg != 0 && li->textorg != li->dataorg,
	   "info textorg=%p (+%lu) != dataorg", li->textorg, li->textsize);
	ck(li->datasize > 0 && (char *)cnt >= (char *)li->dataorg
	   && (char *)cnt < (char *)li->dataorg + li->datasize,
	   "greet_count %p inside [dataorg, +dataorg+%lu)", cnt, li->datasize);
	ck(greetf > (void *)db && (char *)greetf < (char *)db + 0x10000,
	   "greet descriptor %p near data base (oracle: dataorg+8)", greetf);
	ck(strstr(li->filename, "libgreet") != 0, "info filename: %s", li->filename);

	/* ---- 4. constructor side effect: call into the loaded module ---- */
	long hk = __aix_loader_open(kmod, &img);
	ck(hk > 0, "open(%s): h=%ld", kmod, hk);
	if (hk > 0) {
		int (*flag)(void) = (int (*)(void))__aix_loader_sym(hk, "kmod_flag");
		ck(flag != 0, "sym(kmod, \"kmod_flag\"): %p", (void *)flag);
		if (flag) {
			int r = flag();
			ck(r == 42, "kmod_flag(): %d (constructor ran on open: init=42 pattern)", r);
		}
		void *seen = __aix_loader_sym(hk, "kmod_init_seen");
		ck(seen && *(int *)seen == 42, "kmod_init_seen data: %d",
		   seen ? *(int *)seen : -1);
		ck(__aix_loader_close(hk) == 0, "close(kmod): r=0");
	}

	/* ---- 5. close, reopen, bogus handles ---- */
	ck(__aix_loader_close(h) == 0, "close(h): r=0");
	ck(__aix_loader_close(h2) == 0, "close(h2): r=0");
	long h3 = __aix_loader_open(greet, &img);
	ck(h3 > 0 && __aix_loader_sym(h3, "greet") != 0,
	   "reopen after close: h=%ld sym ok", h3);
	ck(__aix_loader_close(h3) == 0, "close(h3): r=0");
	ck(__aix_loader_sym(h, "greet") == 0, "sym on closed handle: %p",
	   __aix_loader_sym(h, "greet"));
	ck(__aix_loader_data_base(9999) == 0 && errno == EINVAL,
	   "data_base(9999): errno=%d (EINVAL)", errno);
	ck(__aix_loader_info(9999, buf) != 0 && errno == EINVAL,
	   "info(9999): errno=%d (EINVAL)", errno);
	ck(__aix_loader_close(9999) != 0 && errno == EINVAL,
	   "close(9999): errno=%d (EINVAL)", errno);

	/* ---- 6. error paths (oracle: kloader-dl, VM) ---- */
	long hn = __aix_loader_open("kmod-no-such-lib.a(shr_64.o)", &img);
	ck(hn < 0 && errno == ENOENT, "open(nonexistent file, member syntax): r=%ld errno=%d (ENOENT)", hn, errno);
	long hf = __aix_loader_open("kmod-no-such-file.a", &img);
	ck(hf < 0 && errno == ENOENT, "open(nonexistent file): r=%ld errno=%d (ENOENT)", hf, errno);
	/* a VALID archive with a bogus member: the member-lookup ENOENT */
	long hm = __aix_loader_open("./libgreet.a(nosuchmember.o)", &img);
	ck(hm < 0 && errno == ENOENT, "open(valid archive, bogus member): r=%ld errno=%d (ENOENT)", hm, errno);
	long hd = __aix_loader_open("/tmp", &img);
	ck(hd < 0 && errno == EACCES, "open(non-archive /tmp): r=%ld errno=%d (EACCES)", hd, errno);
	/* a regular file that is not an archive and not XCOFF */
	FILE *f = fopen("kmod-notanarchive.a", "w");
	if (f) { fputs("not an archive at all", f); fclose(f); }
	long hb = __aix_loader_open("kmod-notanarchive.a", &img);
	ck(hb < 0 && errno == EACCES, "open(bad magic): r=%ld errno=%d (EACCES)", hb, errno);
	remove("kmod-notanarchive.a");
	/* a non-<bigaf> file WITH member syntax: the archive magic check
	 * (the fixture is >128 bytes so the size check does not fire) */
	FILE *f2 = fopen("kmod-notbigaf.a", "w");
	if (f2) {
		for (int i = 0; i < 20; i++)
			fputs("not a big archive at all. ", f2);
		fclose(f2);
	}
	long hb2 = __aix_loader_open("kmod-notbigaf.a(shr_64.o)", &img);
	ck(hb2 < 0 && errno == EACCES, "open(non-archive + member syntax): r=%ld errno=%d (EACCES)", hb2, errno);
	remove("kmod-notbigaf.a");

	/* ---- 7. broken dependency: close must not run its fini ----
	 * libparent.a(shr_64.o) pulls libbad.a(shr_64.o) in as a dep; the
	 * crafted member's relocation fails, so it stays in the open's tree
	 * marked broken with unrelocated __rtinit slots (link-time vaddrs --
	 * small integers). The open itself succeeds (failed deps are
	 * tolerated); close must skip the broken module's fini entries.
	 * Risky LAST: without the guard this faults the process, so every
	 * earlier observation survives. */
	if (make_fixtures()) {
		long hp = __aix_loader_open("./libparent.a(shr_64.o)", &img);
		ck(hp > 0, "open(libparent, broken dep): h=%ld errno=%d", hp, errno);
		if (hp > 0) {
			int cr = __aix_loader_close(hp);
			ck(cr == 0, "close after broken dep: r=%d errno=%d", cr, errno);
		}
		remove("./libx.a");
		remove("./libparent.a");
	} else {
		ck(0, "fixtures libx.a/libparent.a not built (need libkmodmod.a + libgreet.a): broken-dep check FAILED");
	}

	printf("%s kmodload (%d/%d checks)\n", nfail ? "FAIL" : "OK",
	       ncheck - nfail, ncheck);
	return nfail ? 1 : 0;
}

#endif