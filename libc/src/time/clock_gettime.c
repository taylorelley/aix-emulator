/* aixlibc: clocks from the time base, as AIX's libc reads them without a
 * system call (docs/abi/aixemu.md "Time"): when _system_configuration's
 * rtc_type (+96) is 2, nanoseconds = (TB + _system_TB_config[0]) * Xint /
 * Xfrac, with Xint at +116 and Xfrac at +120; without the offset the same
 * formula gives a monotonic clock. CPU-time clocks use times(). */
#include <time.h>
#include <errno.h>
#include <sys/times.h>
#include <unistd.h>
#include "kernel.h"
#include "syscall.h"

static unsigned long tb(void)
{
	unsigned long t;
	__asm__ volatile("mftb %0" : "=r"(t));
	return t;
}

static unsigned long tb_ns(unsigned long t)
{
	const char *sc = __k_system_configuration;
	unsigned xint = *(const unsigned *)(sc + 116), xfrac = *(const unsigned *)(sc + 120);
	if (!xint || !xfrac)
		xint = xfrac = 1;
	return (unsigned long)((unsigned __int128)t * xint / xfrac);
}

int __clock_gettime(clockid_t clk, struct timespec *ts)
{
	unsigned long ns;
	switch (clk) {
	case CLOCK_REALTIME:
		ns = tb_ns(tb() + __k_system_TB_config[0]);
		break;
	case CLOCK_MONOTONIC:
#ifdef CLOCK_MONOTONIC_RAW
	case CLOCK_MONOTONIC_RAW:
#endif
		ns = tb_ns(tb());
		break;
	case CLOCK_PROCESS_CPUTIME_ID:
	case CLOCK_THREAD_CPUTIME_ID: {
		struct tms t;
		times(&t);
		ns = (unsigned long)(t.tms_utime + t.tms_stime) * (1000000000UL / sysconf(_SC_CLK_TCK));
		break;
	}
	default:
		errno = EINVAL;
		return -1;
	}
	ts->tv_sec = ns / 1000000000UL;
	ts->tv_nsec = ns % 1000000000UL;
	return 0;
}

weak_alias(__clock_gettime, clock_gettime);
