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
 * Expected: "ksysinfo: done" and exit 0 (observation probe). */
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
	}

	/* S3: read_sysconfig kernel call, benign shapes first */
	{
		static char buf[256];
		errno = 0;
		long r = read_sysconfig(0, 0, 0, 0);
		printf("OBS S3 read_sysconfig(0,0,0,0) = %ld errno=%d\n", r, errno);
		memset(buf, 0, sizeof buf);
		errno = 0;
		r = read_sysconfig((long)buf, sizeof buf, 0, 0);
		printf("OBS S3 read_sysconfig(buf,256,0,0) = %ld errno=%d buf[0..15]=%02x %02x %02x %02x %02x %02x %02x %02x\n",
		       r, errno, (unsigned char)buf[0], (unsigned char)buf[1], (unsigned char)buf[2],
		       (unsigned char)buf[3], (unsigned char)buf[4], (unsigned char)buf[5],
		       (unsigned char)buf[6], (unsigned char)buf[7]);
	}

	/* S4: sysconfig kernel call, commands 0..15 */
	for (long cmd = 0; cmd <= 15; cmd++) {
		errno = 0;
		long r = sysconfig(cmd, 0, 0, 0);
		printf("OBS S4 sysconfig(%ld,0,0,0) = %ld errno=%d\n", cmd, r, errno);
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
		}
	}

	printf("ksysinfo: done\n");
	return 0;
}
