/* M4 fact-gathering, Area 2: what programs read for system information --
 * uname(), the _system_configuration kernel data words, and the sysconfig /
 * read_sysconfig kernel calls. Runs UNCHANGED on the AIX VM (IBM libc) and
 * under aixemu with the open libc; the two output streams are the comparison.
 *
 * Phases (bounded, deterministic, no hangs):
 *  S1  uname(): all five fields verbatim, plus gethostname().
 *  S2  _system_configuration: dump words 0..31 (offsets 0..255) and
 *      _system_TB_config[0..1]. Known fields (docs/abi/aixemu.md "Time"):
 *      rtc_type @+96 (2 = time base), Xint @+116, Xfrac @+120.
 *  S3  read_sysconfig (kernel call): two argument shapes, results recorded.
 *      Benign shapes first; a crash here would still leave S1/S2 printed.
 *  S4  sysconfig (kernel call): commands 0..15 with null arguments, results
 *      recorded (last phase: an exotic command crashing the probe costs
 *      nothing earlier).
 *  S5  public sysconf(): a bounded list of _SC_ values (same header on both
 *      platforms).
 *
 * Interface facts: _system_configuration and _system_TB_config are kernel
 * DATA imports (class UA; libc/unix.imp); sysconfig and read_sysconfig are
 * kernel FUNCTION imports (SV3264, libc/unix.imp). The open sysroot's
 * _SC_* values are AIX-numbered (unistd.h: _SC_CLK_TCK 2, _SC_PAGESIZE 48,
 * _SC_NPROCESSORS_CONF 71, _SC_NPROCESSORS_ONLN 72).
 *
 * Build and run (host):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/ksysinfo.c \
 *       -Wl,-bI:tests/aixemu/progs/ksysinfo.imp -o /tmp/ksysinfo
 * VM:     /tmp/ksysinfo                       (via vm/remote.sh)
 * aixemu: AIXEMU_LIB=build/libc aixemu/aixemu /tmp/ksysinfo
 *
 * Assertion mode (M4 task 7): the probe now asserts the AIX record and exits
 * non-zero on any mismatch, so it can gate a suite. The OBS lines are kept
 * unchanged (the VM record is still readable from the output). Four
 * by-design deltas from the raw VM record are EXPECTED, not failures:
 *  1. nodename/gethostname = "aixemu" (or $AIXEMU_NODENAME) -- the policy
 *     name; the VM's own hostname ("aixvm") must not be chased and the
 *     Linux host name must not leak.
 *  2. Xint@+116 = 1, Xfrac@+120 = 1 (VM: 125/64) -- computed, because
 *     qemu-ppc64's mftb is already nanoseconds (the clock words in
 *     _system_configuration).
 *  3. _system_TB_config[0] is the runtime realtime-monotonic offset
 *     (asserted nonzero only; the VM value is machine-specific).
 *  4. sysconf processor counts are host-derived (deferred by ruling) --
 *     printed, not asserted.
 * On the VM itself, delta 1 makes the nodename check fail by design: the
 * assertion record is aixemu's, the VM run is the observation it was
 * built from. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <sys/utsname.h>

extern char _system_configuration[];   /* kernel data (UA import) */
extern unsigned long _system_TB_config[];
long read_sysconfig(long, long, long, long);
long sysconfig(long, long, long, long);

static int fails;

static void ckl(const char *what, long got, long want)
{
	if (got != want) {
		printf("FAIL %s: %ld, want %ld\n", what, got, want);
		fails++;
	}
}

static void cks(const char *what, const char *got, const char *want)
{
	if (!got || strcmp(got, want)) {
		printf("FAIL %s: [%s], want [%s]\n", what, got ? got : "(null)", want);
		fails++;
	}
}

/* uname/gethostname nodename policy (docs/abi/aixemu.md): $AIXEMU_NODENAME
 * when set and non-empty, else "aixemu". The host hostname is never read. */
static const char *want_nodename(void)
{
	const char *e = getenv("AIXEMU_NODENAME");
	return (e && *e) ? e : "aixemu";
}

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);
	printf("ksysinfo: M4 area-2 probe (pid %ld)\n", (long)getpid());

	/* S1: uname */
	{
		struct utsname u;
		memset(&u, 0, sizeof u);
		errno = 0;
		int r = uname(&u);
		const int r0 = r;
		printf("OBS S1 uname r=%d errno=%d\n", r, errno);
		printf("OBS S1 sysname=[%s]\n", u.sysname);
		printf("OBS S1 nodename=[%s]\n", u.nodename);
		printf("OBS S1 release=[%s]\n", u.release);
		printf("OBS S1 version=[%s]\n", u.version);
		printf("OBS S1 machine=[%s]\n", u.machine);
		char hn[256];
		errno = 0;
		r = gethostname(hn, sizeof hn);
		hn[sizeof hn - 1] = 0;
		printf("OBS S1 gethostname r=%d errno=%d name=[%s]\n", r, errno, hn);
		ckl("S1 uname r", r0, 0);
		cks("S1 sysname", u.sysname, "AIX");
		cks("S1 release", u.release, "2");
		cks("S1 version", u.version, "7");
		cks("S1 machine", u.machine, "000000000000");
		/* utsname.nodename is char[32]: a longer name is cut to 31 bytes */
		char want_un[32];
		snprintf(want_un, sizeof want_un, "%s", want_nodename());
		cks("S1 nodename", u.nodename, want_un);
		ckl("S1 gethostname r", r, 0);
		cks("S1 gethostname", hn, want_nodename());
	}

	/* S2: _system_configuration words */
	{
		const unsigned long *cfg = (const unsigned long *)_system_configuration;
		printf("OBS S2 _system_configuration words (offset: value), nonzero only:\n");
		for (int i = 0; i < 32; i++)
			if (cfg[i])
				printf("OBS S2   +%d (0x%x): %lx\n", 8 * i, 8 * i, cfg[i]);
		printf("OBS S2   known fields (32-bit): rtc_type@+96=%d Xint@+116=%d Xfrac@+120=%d\n",
		       ((const int *)_system_configuration)[96 / 4],
		       ((const int *)_system_configuration)[116 / 4],
		       ((const int *)_system_configuration)[120 / 4]);
		printf("OBS S2 _system_TB_config[0..1]=%lx %lx\n",
		       _system_TB_config[0], _system_TB_config[1]);
		/* The AIX record: the nonzero words of the VM dump, with the two
		 * computed clock words as aixemu fills them (Xint/Xfrac halves
		 * = 1 under qemu's ns mftb -- by-design delta 2). Words not
		 * listed must be zero, as on the VM. */
		static const struct { int off; unsigned long val; } want[] = {
			{0, 0x200010000UL}, {8, 0x30800000000040UL}, {16, 0x400000001UL},
			{24, 0x800000008000UL}, {40, 0x8000000080UL}, {48, 0x8000000080UL},
			{96, 0x200000000UL}, {104, 0x3UL},
			{112, 0xa00000001UL}, /* VM a0000007d: Xint half computed */
			{120, 0x100000017UL}, /* VM 4000000017: Xfrac half computed */
			{128, 0x100000000UL}, {136, 0x100000020UL}, {144, 0x400000004UL},
			{152, 0x100000000UL}, {160, 0x190UL}, {168, 0x190UL},
			{176, 0xffffffffffffffffUL}, {184, 0x6400000000UL},
			{192, 0x300000004UL}, {200, 0x100000002UL}, {208, 0x10000000UL},
			{216, 0x3000000UL}, {224, 0x100000000UL}, {232, 0x4d020000000000UL},
			{248, 0x100000000UL},
		};
		for (int i = 0; i < 32; i++) {
			unsigned long w = 0;
			for (size_t j = 0; j < sizeof want / sizeof want[0]; j++)
				if (want[j].off == 8 * i)
					w = want[j].val;
			char what[32];
			snprintf(what, sizeof what, "S2 cfg word +%d", 8 * i);
			ckl(what, (long)cfg[i], (long)w);
		}
		ckl("S2 rtc_type@+96", ((const int *)_system_configuration)[96 / 4], 2);
		ckl("S2 Xint@+116", ((const int *)_system_configuration)[116 / 4], 1);
		ckl("S2 Xfrac@+120", ((const int *)_system_configuration)[120 / 4], 1);
		ckl("S2 _system_TB_config[1]", (long)_system_TB_config[1], 0x6b18ff7eL);
		/* TB[0] is the runtime realtime-monotonic offset: nonzero only
		 * (by-design delta 3; the VM value is machine-specific). */
		ckl("S2 _system_TB_config[0] nonzero", _system_TB_config[0] != 0, 1);
	}

	/* S3: read_sysconfig kernel call, benign shapes first */
	{
		static char buf[256];
		errno = 0;
		long r = read_sysconfig(0, 0, 0, 0);
		const long r1 = r;
		const int e1 = errno;
		printf("OBS S3 read_sysconfig(0,0,0,0) = %ld errno=%d\n", r, errno);
		memset(buf, 0, sizeof buf);
		errno = 0;
		r = read_sysconfig((long)buf, sizeof buf, 0, 0);
		printf("OBS S3 read_sysconfig(buf,256,0,0) = %ld errno=%d buf[0..15]=%02x %02x %02x %02x %02x %02x %02x %02x\n",
		       r, errno, (unsigned char)buf[0], (unsigned char)buf[1], (unsigned char)buf[2],
		       (unsigned char)buf[3], (unsigned char)buf[4], (unsigned char)buf[5],
		       (unsigned char)buf[6], (unsigned char)buf[7]);
		/* The VM record: (0,0,0,0) -> r=22 with errno untouched;
		 * (buf,256,0,0) -> r=0 with the buffer untouched. */
		ckl("S3 read_sysconfig(0,0,0,0) r", r1, 22);
		ckl("S3 read_sysconfig(0,0,0,0) errno", e1, 0);
		ckl("S3 read_sysconfig(buf,256,0,0) r", r, 0);
		ckl("S3 read_sysconfig(buf,256,0,0) errno", errno, 0);
		for (size_t i = 0; i < sizeof buf; i++)
			if ((unsigned char)buf[i]) {
				printf("FAIL S3 read_sysconfig(buf,...) touched the buffer (byte %zu = %02x)\n",
				       i, (unsigned char)buf[i]);
				fails++;
				break;
			}
	}

	/* S4: sysconfig kernel call, commands 0..15 */
	{
		/* The VM record: cmds 8/11/14 return 0; the observed commands
		 * fail with the AIX errnos below. errno is asserted for every
		 * command (the probe zeroes it first and successful AIX kernel
		 * calls never set it). */
		static const long want_r[] = { -1, -1, -1, -1, -1, -1, -1, -1,
					       0, -1, -1, 0, -1, -1, 0, -1 };
		static const int want_e[] = { 22, 2, 2, 14, 22, 22, 19, 14,
					      0, 22, 22, 0, 28, 14, 0, 28 };
		for (long cmd = 0; cmd <= 15; cmd++) {
			errno = 0;
			long r = sysconfig(cmd, 0, 0, 0);
			printf("OBS S4 sysconfig(%ld,0,0,0) = %ld errno=%d\n", cmd, r, errno);
			char what[32];
			snprintf(what, sizeof what, "S4 sysconfig(%ld) r", cmd);
			ckl(what, r, want_r[cmd]);
			snprintf(what, sizeof what, "S4 sysconfig(%ld) errno", cmd);
			ckl(what, errno, want_e[cmd]);
		}
	}

	/* S5: public sysconf */
	{
		static const struct { int name; const char *label; } sc[] = {
			{_SC_CLK_TCK, "_SC_CLK_TCK"}, {_SC_PAGESIZE, "_SC_PAGESIZE"},
			{_SC_NPROCESSORS_CONF, "_SC_NPROCESSORS_CONF"},
			{_SC_NPROCESSORS_ONLN, "_SC_NPROCESSORS_ONLN"},
		};
		for (size_t i = 0; i < sizeof sc / sizeof sc[0]; i++) {
			errno = 0;
			long v = sysconf(sc[i].name);
			printf("OBS S5 sysconf(%s=%d) = %ld errno=%d\n", sc[i].label, sc[i].name, v, errno);
			if (sc[i].name == _SC_CLK_TCK)
				ckl("S5 CLK_TCK", v, 100);
			else if (sc[i].name == _SC_PAGESIZE)
				ckl("S5 PAGESIZE", v, 4096);
			/* _SC_NPROCESSORS_CONF/ONLN: host-derived, deferred by
			 * ruling (by-design delta 4) -- printed, not asserted. */
		}
	}

	printf("ksysinfo: done\n");
	if (fails)
		printf("ksysinfo: FAIL (%d)\n", fails);
	else
		printf("ksysinfo: PASS\n");
	return fails ? 1 : 0;
}
