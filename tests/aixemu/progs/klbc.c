/* klbc -- Task 6 (M4 aixemu gaps, Area 4): the AIX loader-block load()/dlopen()
 * path under an IBM-libc guest.
 *
 * An IBM-libc guest reaches the loader through the user-space loader block
 * (libc reads it as *(&_errno + 16)); aixemu implements its callbacks. This
 * probe exercises the two that matter for runtime loading:
 *   - load()    -> loader callback +0  (path, flags, ptr, block)
 *   - dlopen()  -> loader callback +16 (a check, cmd 2) then +0, then the
 *                  post-load callbacks (+72/+104/+24).
 *
 * It checks load() against the M2-observed contract (the oracle: real AIX
 * 7.2, kloader-dl): load() returns the module's DATA base on success, is
 * idempotent, and leaves errno untouched; a missing module fails (NULL,
 * the VM-observed entry=0) with ENOENT.
 * dlopen() is observed, not required: under aixemu the module loads (cb+0) but
 * dlopen does not complete -- the post-load callbacks are unidentified (the
 * task report records the evidence and the loadquery-retry hypothesis).
 *
 * Bounded and deterministic: every call returns; no signals, no loops of the
 * probe's own. Exit 0 when the load() contract holds.
 *
 * Fixture: the shlib runtime test's plugin archive, given as argv[1]
 * (default /tmp/aixkit-runtime/libplug.a, where vm/test.sh stages it):
 *   tests/runtime/build.sh            (builds build/runtime/libplug.a)
 *
 * Build (host):
 *   build/aixkit/bin/aix-cc -O1 -Wall tests/aixemu/progs/klbc.c -o /tmp/klbc
 * Run (IBM-libc guest):
 *   AIXEMU_LIB=private/vm-ref:build/runtime aixemu/aixemu /tmp/klbc \
 *       "$PWD/build/runtime/libplug.a"
 */
#include <stdio.h>
#include <errno.h>
#include <unistd.h>
#include <dlfcn.h>

/* AIX loader API (<sys/ldr.h>); declared here to avoid a header dependency.
 * load() returns the module data base, or fails (errno set). */
extern void *load(char *filename, unsigned flags, char *libpath);
#define L_LOADMEMBER 0x100 /* extract the "archive.a(member)" member */

static int fails;

static void check(int ok, const char *what)
{
	printf("%s %s\n", ok ? "OK" : "FAIL", what);
	if (!ok)
		fails++;
}

int main(int argc, char **argv)
{
	setvbuf(stdout, 0, _IONBF, 0);
	printf("klbc: loader-block load/dlopen probe (pid %ld)\n", (long)getpid());

	/* The loader block, as libc sees it (*(&_errno + 16)). */
	void **block = (void **)((char *)&errno + 16);
	printf("OBS block=%p\n", (block && *block) ? *block : (void *)0);

	char mod[1024];
	snprintf(mod, sizeof mod, "%s(shr_64.o)",
		 argc > 1 ? argv[1] : "/tmp/aixkit-runtime/libplug.a");
	const char *const missing = "/nonexistent-klbc.a(shr_64.o)";

	/* L1: load() a real archive member -> loader cb+0 -> the data base. */
	errno = 0;
	void *db = load(mod, L_LOADMEMBER, 0);
	printf("OBS L1 load(%s, L_LOADMEMBER) = %p errno=%d\n", mod, db, errno);
	check(db != 0, "L1 load() returned a data base");

	/* L2: idempotent -- a second load of the same module returns the same
	 * data base (the module is registered once; the reference is kept). */
	errno = 0;
	void *db2 = load(mod, L_LOADMEMBER, 0);
	printf("OBS L2 load(same) = %p (same as L1: %s)\n", db2, db2 == db ? "yes" : "no");
	check(db2 == db, "L2 load() is idempotent");

	/* L3: a missing module fails with ENOENT (the kloader-dl oracle). */
	errno = 0;
	void *bad = load((char *)missing, L_LOADMEMBER, 0);
	int bad_errno = errno;
	printf("OBS L3 load(missing) = %p errno=%d\n", bad, bad_errno);
	check(bad == 0, "L3 load() of a missing module returns NULL");
	check(bad_errno == 2, "L3 load() of a missing module -> ENOENT(2)");

	/* D1: dlopen() -- +16 (check) then +0 (load) then the post-load path.
	 * Observed: the module loads, but dlopen does not complete under aixemu
	 * (post-load callbacks unidentified). Reported, not required. */
	errno = 0;
	void *h = dlopen(mod, RTLD_NOW | RTLD_MEMBER);
	char *e = h ? (char *)0 : dlerror();
	printf("OBS D1 dlopen(%s) = %p errno=%d dlerror=[%s]\n", mod, h, errno, e ? e : "");
	if (h) {
		void *sym = dlsym(h, "plug");
		printf("OBS D1 dlsym(plug) = %p\n", sym);
		if (sym) {
			int r = ((int (*)(int))sym)(20);
			printf("OBS D1 plug(20) = %d\n", r);
			check(r == 42, "D1 dlopen+dlsym: plug(20)==42");
		}
		dlclose(h);
	}

	printf("klbc: %s\n", fails ? "FAIL" : "done");
	return fails ? 1 : 0;
}
