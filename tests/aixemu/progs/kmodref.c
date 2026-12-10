/* kmodref: module identity + refcount probe (task-3 controller ruling).
 *
 * IBM on the VM (m2-vm-results.md, kmod2test): two dlopen handles of one
 * module reference the SAME module (refcount 2->1->0); the dtor runs
 * ONCE, on the LAST close; dlopen after the last close reuses the handle
 * value. This probe pins that behaviour:
 *  - two handles of one module are the SAME instance (dlsym addresses
 *    equal; loadquery lists it ONCE while both are open);
 *  - closing one handle leaves the module alive and usable through the
 *    other, and the dtor has NOT run (marker file absent);
 *  - the last close runs the dtor (marker file present) and the module
 *    disappears from loadquery;
 *  - a dlopen after the last close reuses a handle value.
 *
 * The test module (libkmod3.a, built -O0 so the ctor/dtor are wired via
 * __rtinit -- clang drops unused static constructors at -O1+) has a
 * constructor that sets a flag and a destructor that writes ./kmod3.dtor,
 * the observable side effect. This file is dual-role: compiled
 * -DKMOD3_MODULE it is the module's source.
 *
 * Build (from the repo root, after libc/build.sh):
 *   kit=build/aixkit/bin
 *   $kit/aix-cc -O0 -shared -DKMOD3_MODULE tests/aixemu/progs/kmodref.c \
 *       -o build/runtime/shr_64.o
 *   ( cd build/runtime && ../../$kit/aix-ar rc libkmod3.a shr_64.o \
 *       && rm -f shr_64.o )
 *   $kit/aix-cc -O1 tests/aixemu/progs/kmodref.c -o build/runtime/kmodref \
 *       -Lbuild/libc
 * Run under aixemu (from build/runtime):
 *   AIXEMU_LIB=../libc:. ../../aixemu/aixemu ./kmodref
 * RED state (pre-refcount core): the two handles are distinct instances
 * -- the same-instance, loadquery-once and dtor-timing checks fail.
 */
#ifdef KMOD3_MODULE

#include <stdio.h>

int kmod3_init_seen;
__attribute__((constructor)) static void kmod3_init(void) { kmod3_init_seen = 42; }
__attribute__((destructor)) static void kmod3_fini(void)
{
	FILE *f = fopen("./kmod3.dtor", "w");
	if (f) {
		fputs("x", f);
		fclose(f);
	}
}
int kmod3_flag(void) { return kmod3_init_seen; }

#else

#include <dlfcn.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ldr.h>
#include <unistd.h>

static int ncheck, nfail;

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

/* How many loadquery(L_GETINFO) records mention name? Bounded walk.
 * The buffer is zeroed first: an empty list leaves only the next-word
 * written, and a stale filename from an earlier query would otherwise
 * be read by the walk. */
static int lq_count(const char *name)
{
	static char qbuf[8192];
	memset(qbuf, 0, sizeof qbuf);
	if (loadquery(L_GETINFO, qbuf, sizeof qbuf) == -1)
		return -1;
	int matches = 0, walked = 0;
	for (struct ld_info *lp = (struct ld_info *)qbuf;
	     lp && walked < 64;
	     lp = lp->ldinfo_next
		     ? (struct ld_info *)((char *)lp + lp->ldinfo_next) : 0, walked++)
		if (strstr(lp->ldinfo_filename, name))
			matches++;
	return matches;
}

int main(int argc, char **argv)
{
	setvbuf(stdout, 0, _IONBF, 0);
	const char *spec = argc > 1 ? argv[1] : "./libkmod3.a(shr_64.o)";

	remove("./kmod3.dtor");

	/* two handles of the same module: new handle per call, SAME module */
	void *h1 = dlopen(spec, RTLD_NOW | RTLD_MEMBER);
	void *h2 = dlopen(spec, RTLD_NOW | RTLD_MEMBER);
	ck(h1 && h2 && h1 != h2,
	   "dlopen twice: h1=%p h2=%p (new handle per call)", h1, h2);
	if (!h1 || !h2)
		return 1;

	void *s1 = dlsym(h1, "kmod3_init_seen");
	void *s2 = dlsym(h2, "kmod3_init_seen");
	ck(s1 && s1 == s2,
	   "same module instance: dlsym(h1)=%p dlsym(h2)=%p (IBM refcount parity)",
	   s1, s2);

	int listed = lq_count("libkmod3");
	ck(listed == 1, "loadquery lists the module ONCE while two handles "
	   "are open (got %d)", listed);

	/* close one handle: the module stays alive through the other */
	int r1 = dlclose(h1);
	ck(r1 == 0, "dlclose(h1): r=%d", r1);
	int (*flag)(void) = (int (*)(void))dlsym(h2, "kmod3_flag");
	int v = flag ? flag() : -1;
	ck(v == 42, "flag() through h2 after closing h1: %d (module alive)", v);
	ck(access("./kmod3.dtor", F_OK) != 0,
	   "dtor has NOT run after the first close (IBM: last close only)");

	/* the last close runs the fini and drops the module */
	int r2 = dlclose(h2);
	ck(r2 == 0, "dlclose(h2): r=%d", r2);
	ck(access("./kmod3.dtor", F_OK) == 0,
	   "dtor ran on the last close (marker written)");
	listed = lq_count("libkmod3");
	ck(listed == 0, "loadquery no longer lists the module after the "
	   "last close (got %d)", listed);

	/* handle reuse after the last close (VM-observed for IBM too) */
	void *h3 = dlopen(spec, RTLD_NOW | RTLD_MEMBER);
	ck(h3 && (h3 == h1 || h3 == h2),
	   "dlopen after last close: h3=%p (reused: %d)", h3,
	   h3 == h1 || h3 == h2);
	if (h3)
		dlclose(h3);
	ck(access("./kmod3.dtor", F_OK) == 0, "marker still present");
	remove("./kmod3.dtor");

	printf("%s kmodref (%d/%d checks)\n", nfail ? "FAIL" : "OK",
	       ncheck - nfail, ncheck);
	return nfail ? 1 : 0;
}

#endif
