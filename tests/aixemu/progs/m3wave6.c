/* m3wave6: the zero-usage stubs — utmp/utmpx `_r', getuinfo*, gettimer
 * (missing-exports plan, Task 6).
 *
 * Purpose: the 10 HANDOFF-named zero-usage families (the 7 utmp/utmpx
 * `_r' names + getuinfo/getuinfo_r/getuinfox — analysis §5.2: no
 * 64-bit binary imports them; 32-bit-relevant only) and gettimer
 * (kdb_64 + liblvm.a members — the controller ruling assigned it here
 * after it was unassigned in wave 4). All are ENOSYS stubs per TODO
 * #4; this probe pins the convention (-1/ENOSYS) and the export
 * surface.
 *
 * Signatures: the utmp `_r' family per AIX 7.2's <utmp.h>/<utmpx.h>
 * (private reference; the ! _NO_PROTO prototype sections — the open
 * sysroot carries neither header; utmpname_r uses the POSIX 1003.4a
 * Draft 7 int form, the header's _AIX32_THREADS branch being void).
 * getuinfo and gettimer are declared in no usable header — guess-free
 * `void' forms (sys/timers.h maps gettimer(a,b) to the unprototyped
 * getinterval(a,b)).
 *
 * Build and run (link the archive directly, as for the m3wave1 probe):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/m3wave6.c \
 *       -o /tmp/m3wave6 build/libc/libc.a
 *   AIXEMU_LIB=build/libc timeout 30 aixemu/aixemu /tmp/m3wave6
 * RED before the Task-6 stubs: the -nostdlib link fails — the sysroot's
 * link-only stub libc.a masks the gap under the default link, so add
 * -nostdlib:
 *   build/aixkit/bin/aix-cc -O1 -nostdlib tests/aixemu/progs/m3wave6.c \
 *       build/sysroot/usr/lib/crt0_64.o build/libc/libc.a \
 *       build/sysroot/usr/lib/libgcc.a -o /tmp/m3wave6
 *   -> undefined reference to `.getutent_r', `.getuinfo', ... (the 11)
 * and the stub-linked binary fails to load under AIXEMU_LIB=build/libc:
 *   "getutent_r not exported by libc.a(shr_64.o)" (and the other 10).
 */
#include <errno.h>
#include <stdio.h>

/* Opaque per the private headers; pointer-only use. */
struct utmp;
struct _utmp_data;
struct utmpx;
struct utmpx_data;

/* Hand-declared per AIX 7.2 <utmp.h>/<utmpx.h> (see header). */
int getutent_r(struct utmp **, struct _utmp_data *);
int getutid_r(const struct utmp *, struct utmp **, struct _utmp_data *);
int getutline_r(const struct utmp *, struct utmp **, struct _utmp_data *);
int utmpname_r(char *, struct _utmp_data *);
int getutxent_r(struct utmpx **, struct utmpx_data *);
int getutxid_r(const struct utmpx *, struct utmpx **, struct utmpx_data *);
int getutxline_r(const struct utmpx *, struct utmpx **, struct utmpx_data *);
/* Declared in no usable header (internal; guess-free void form). */
int getuinfo(void);
int getuinfo_r(void);
int getuinfox(void);
int gettimer(void);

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

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);

	/* ---- the utmp/utmpx `_r' family (zero 64-bit usage) ---- */
	errno = 0;
	chk_enosys(getutent_r(0, 0), "getutent_r ENOSYS");
	errno = 0;
	chk_enosys(getutid_r(0, 0, 0), "getutid_r ENOSYS");
	errno = 0;
	chk_enosys(getutline_r(0, 0, 0), "getutline_r ENOSYS");
	errno = 0;
	chk_enosys(utmpname_r((char *)"utmp", 0), "utmpname_r ENOSYS");
	errno = 0;
	chk_enosys(getutxent_r(0, 0), "getutxent_r ENOSYS");
	errno = 0;
	chk_enosys(getutxid_r(0, 0, 0), "getutxid_r ENOSYS");
	errno = 0;
	chk_enosys(getutxline_r(0, 0, 0), "getutxline_r ENOSYS");

	/* ---- the getuinfo* family (zero 64-bit usage) ---- */
	errno = 0;
	chk_enosys(getuinfo(), "getuinfo ENOSYS");
	errno = 0;
	chk_enosys(getuinfo_r(), "getuinfo_r ENOSYS");
	errno = 0;
	chk_enosys(getuinfox(), "getuinfox ENOSYS");

	/* ---- gettimer (kdb_64 + liblvm members; the ruling) ---- */
	errno = 0;
	chk_enosys(gettimer(), "gettimer ENOSYS");

	if (fails) {
		printf("FAIL m3wave6 (%d)\n", fails);
		return 1;
	}
	printf("OK m3wave6\n");
	return 0;
}
