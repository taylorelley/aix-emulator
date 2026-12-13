/* m3wave1: wave 1 quick-win exports — rpmatch, sys_errlist/sys_nerr/
 * sys_siglist, and the _B1_load stub (missing-exports plan, Task 0).
 *
 * Purpose: these three families are the quick wins that unblock 15 IBM
 * 64-bit programs (usage analysis §3.2): rpmatch is imported by 7 (at, atq,
 * atrm, cronadm, crontab, chfs64, defragfs), sys_errlist by 5
 * (livedumpstart, errdemon, cfglivedump, dumpdata, kdb_64), and _B1_load by
 * 8 (at, atq, atrm, cronadm, crontab, ipcs, ps, cron).
 *
 * Checks:
 * - rpmatch per de-facto (glibc/AIX) first-character semantics: a "y"-style
 *   response returns 1, a "n"-style response returns 0, anything else -1;
 *   case-insensitive. NULL and "" are uninterpretable (-1).
 * - sys_nerr > 0 and sys_errlist is indexed by AIX errno value (macros.facts
 *   numbering: EINVAL 22, ECONNREFUSED 79, ...). sys_nerr is the highest
 *   valid index (EOVERFLOW 127), so every entry 1..sys_nerr is in range and
 *   a non-empty string; the well-known entries carry the public AIX strings
 *   *(assumed)* — the exact strings are not recorded as facts yet, a VM
 *   probe can tighten them.
 * - sys_siglist is indexed by AIX signal number (macros.facts: SIGHUP 1 ...
 *   SIGVTALRM 34; <signal.h> carries the AIX numbering). Every slot up to
 *   NSIG-1 is a non-empty string; the well-known ones carry the standard
 *   BSD-style strings *(assumed)*.
 * - _B1_load is callable and returns the documented stub value -1 with
 *   errno ENOSYS *(assumed)*: undocumented internal (batch/cron loader, not
 *   in any header); TODO #4 allows ENOSYS stubs.
 *
 * Build and run (link the archive directly, as for the rwlock probe):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/m3wave1.c \
 *       -o /tmp/m3w1 build/libc/libc.a
 *   AIXEMU_LIB=build/libc timeout 30 aixemu/aixemu /tmp/m3w1
 * RED before wave1.c: the direct link fails — the sysroot's link-only stub
 * libc.a masks the gap under the default link, so add -nostdlib:
 *   build/aixkit/bin/aix-cc -O1 -nostdlib tests/aixemu/progs/m3wave1.c \
 *       build/sysroot/usr/lib/crt0_64.o build/libc/libc.a \
 *       build/sysroot/usr/lib/libgcc.a -o /tmp/m3w1
 *   -> undefined reference to `.rpmatch' / `sys_errlist' / `sys_nerr' /
 *      `sys_siglist' / `._B1_load'
 * (after wave1.c those resolve; the minimal link then only misses `.strcmp',
 * which AIX's libc.a(shr_64.o) does not export — use the default link above)
 * and the stub-linked binary fails to load under AIXEMU_LIB=build/libc:
 *   "rpmatch not exported by libc.a(shr_64.o)".
 */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>

int rpmatch(const char *);
extern char *sys_errlist[];
extern int sys_nerr;
extern char *sys_siglist[];
int _B1_load(void);

static int fails;
static void chk(int ok, const char *what)
{
	if (!ok) {
		printf("FAIL %s\n", what);
		fails++;
	}
}

static void chkstr(const char *s, const char *want, const char *what)
{
	chk(s && !strcmp(s, want), what);
}

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);

	/* ---- rpmatch: de-facto (glibc/AIX) yes/no response parsing ---- */
	chk(rpmatch("yes") == 1, "rpmatch(\"yes\")==1");
	chk(rpmatch("no") == 0, "rpmatch(\"no\")==0");
	chk(rpmatch("Y") == 1, "rpmatch(\"Y\")==1");
	chk(rpmatch("N") == 0, "rpmatch(\"N\")==0");
	chk(rpmatch("y") == 1, "rpmatch(\"y\")==1");
	chk(rpmatch("n") == 0, "rpmatch(\"n\")==0");
	chk(rpmatch("maybe") == -1, "rpmatch(\"maybe\")==-1");
	chk(rpmatch("") == -1, "rpmatch(\"\")==-1");
	chk(rpmatch(NULL) == -1, "rpmatch(NULL)==-1");

	/* ---- sys_nerr / sys_errlist: indexed by AIX errno value ---- */
	printf("sys_nerr=%d\n", sys_nerr);
	chk(sys_nerr > 0 && sys_nerr <= 4096, "sys_nerr sane");
	if (sys_nerr > 0 && sys_nerr <= 4096) {
		for (int i = 1; i <= sys_nerr; i++)
			chk(sys_errlist[i] && *sys_errlist[i], "sys_errlist[i] non-empty");
		/* Public AIX strings *(assumed)*, macros.facts numbering. */
		chkstr(sys_errlist[EPERM], "Not owner", "sys_errlist[EPERM]");
		chkstr(sys_errlist[ENOENT], "No such file or directory", "sys_errlist[ENOENT]");
		chkstr(sys_errlist[EINVAL], "Invalid argument", "sys_errlist[EINVAL]");
		chkstr(sys_errlist[ECONNREFUSED], "Connection refused", "sys_errlist[ECONNREFUSED]");
		chkstr(sys_errlist[ENOSYS], "Function not implemented", "sys_errlist[ENOSYS]");
	}

	/* ---- sys_siglist: indexed by AIX signal number ---- */
	for (int i = 1; i < NSIG; i++)
		chk(sys_siglist[i] && *sys_siglist[i], "sys_siglist[i] non-empty");
	/* Standard BSD-style strings *(assumed)*. */
	chkstr(sys_siglist[SIGHUP], "Hangup", "sys_siglist[SIGHUP]");
	chkstr(sys_siglist[SIGKILL], "Killed", "sys_siglist[SIGKILL]");
	chkstr(sys_siglist[SIGSEGV], "Segmentation fault", "sys_siglist[SIGSEGV]");
	chkstr(sys_siglist[SIGTERM], "Terminated", "sys_siglist[SIGTERM]");

	/* ---- _B1_load: documented stub value ---- */
	errno = 0;
	int r = _B1_load();
	printf("_B1_load=%d errno=%d\n", r, errno);
	chk(r == -1 && errno == ENOSYS, "_B1_load stub: -1/ENOSYS");

	if (fails) {
		printf("FAIL m3wave1 (%d)\n", fails);
		return 1;
	}
	printf("OK m3wave1\n");
	return 0;
}
