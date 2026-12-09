/* M5 (32-bit) survey probe: what a 32-bit program sees from the system --
 * uname() fields, pointer/long widths, and a bounded sysconf() list.
 *
 * Runs UNCHANGED as 32-bit or 64-bit; the two runs on the same AIX VM are
 * the comparison (M5 survey, area 2). Bounded, deterministic, no hangs.
 *
 * Interface facts measured (AIX 7.2 VM, IBM libc):
 *  - uname() sysname/release/version/machine are process-WIDTH INDEPENDENT
 *    (same values from 32-bit and 64-bit processes; machine is not a
 *    per-process 32/64 marker).
 *  - sizeof(void)/sizeof(long) differ by width (4/4 vs 8/8) -- the only
 *    runtime-visible width facts here.
 *
 * Build (32-bit, host open toolchain; VM link with IBM ld):
 *   clang --target=powerpc-ibm-aix -O1 -c tests/aixemu/progs/k32sys.c \
 *       --sysroot=build/aixkit/sysroot -o k32sys.o
 *   # VM:  ld k32sys.o /usr/lib/crt0.o -o k32sys -lc -blibpath:/usr/lib:/lib
 * Build (64-bit comparison, kit):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/k32sys.c -o k32sys64
 * Run: ./k32sys (VM). Expected: "k32sys: done" and exit 0. */
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <sys/utsname.h>

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);

	/* W1: width facts visible to the running program */
	printf("OBS W1 sizeof(void)=%zu sizeof(long)=%zu\n",
	       sizeof(void *), sizeof(long));

	/* W2: uname() -- all five fields verbatim */
	{
		struct utsname u;
		memset(&u, 0, sizeof u);
		errno = 0;
		int r = uname(&u);
		printf("OBS W2 uname r=%d errno=%d\n", r, errno);
		printf("OBS W2 sysname=[%s]\n", u.sysname);
		printf("OBS W2 nodename=[%s]\n", u.nodename);
		printf("OBS W2 release=[%s]\n", u.release);
		printf("OBS W2 version=[%s]\n", u.version);
		printf("OBS W2 machine=[%s]\n", u.machine);
	}

	/* W3: bounded public sysconf list (AIX-numbered _SC_ values) */
	{
		static const struct { int name; const char *label; } sc[] = {
			{_SC_CLK_TCK, "_SC_CLK_TCK"}, {_SC_PAGESIZE, "_SC_PAGESIZE"},
			{_SC_NPROCESSORS_CONF, "_SC_NPROCESSORS_CONF"},
			{_SC_NPROCESSORS_ONLN, "_SC_NPROCESSORS_ONLN"},
		};
		for (size_t i = 0; i < sizeof sc / sizeof sc[0]; i++) {
			errno = 0;
			long v = sysconf(sc[i].name);
			printf("OBS W3 sysconf(%s=%d) = %ld errno=%d\n",
			       sc[i].label, sc[i].name, v, errno);
		}
	}

	printf("k32sys: done\n");
	return 0;
}