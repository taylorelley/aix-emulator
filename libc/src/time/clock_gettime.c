/* aixlibc: clocks from the time base, as AIX's libc reads them without a
 * system call (docs/abi/aixemu.md "Time"): when _system_configuration's
 * rtc_type (+96) is 2, nanoseconds = (TB + _system_TB_config[0]) * Xint /
 * Xfrac, with Xint at +116 and Xfrac at +120; without the offset the same
 * formula gives a monotonic clock. CPU-time clocks use times().
 *
 * 32-bit (M5 task 3): mftb reaches only the low 32 bits of the time base,
 * so tb64() re-reads around mftbu for the full value, and
 * _system_TB_config's elements are 64-bit big-endian (sysroot/abi/abi32.md,
 * ruling 3) -- read as a pair of 32-bit words. The 32-bit path is
 * *(assumed)*: not measured against AIX 32-bit (no task-3 gate uses it). */
#include <time.h>
#include <errno.h>
#include <sys/times.h>
#include <unistd.h>
#include "kernel.h"
#include "syscall.h"

#ifdef __64BIT__
static unsigned long long tb64(void)
{
	unsigned long t;
	__asm__ volatile("mftb %0" : "=r"(t));
	return t;
}
#define TB_OFFSET __k_system_TB_config[0]
#else
static unsigned long long tb64(void)
{
	unsigned long hi, lo, hi2;
	do {
		__asm__ volatile("mftbu %0" : "=r"(hi));
		__asm__ volatile("mftb %0" : "=r"(lo));
		__asm__ volatile("mftbu %0" : "=r"(hi2));
	} while (hi != hi2);
	return ((unsigned long long)hi << 32) | lo;
}
/* Element 0 of _system_TB_config as a 64-bit big-endian pair of 32-bit
 * words (unsigned long is 4 bytes at 32-bit). */
#define TB_OFFSET (((unsigned long long)__k_system_TB_config[0] << 32) \
	| __k_system_TB_config[1])
#endif

static unsigned long long tb_ns(unsigned long long t)
{
	const char *sc = __k_system_configuration;
	unsigned xint = *(const unsigned *)(sc + 116), xfrac = *(const unsigned *)(sc + 120);
	if (!xint || !xfrac)
		xint = xfrac = 1;
#ifdef __64BIT__
	return (unsigned long long)((unsigned __int128)t * xint / xfrac);
#else
	/* (t * xint) / xfrac without a 128-bit intermediate (no __int128 at
	 * 32-bit): exact decomposition
	 *   floor(t*xint/xfrac) = (t/xfrac)*xint + ((t%xfrac)*xint)/xfrac
	 * Every intermediate is <= the result plus xint, so any meaningful
	 * epoch-ns result (fits 64 bits) computes without overflow. */
	return (t / xfrac) * xint + ((t % xfrac) * xint) / xfrac;
#endif
}

int __clock_gettime(clockid_t clk, struct timespec *ts)
{
	unsigned long long ns;
	switch (clk) {
	case CLOCK_REALTIME:
		ns = tb_ns(tb64() + TB_OFFSET);
		break;
	case CLOCK_MONOTONIC:
#ifdef CLOCK_MONOTONIC_RAW
	case CLOCK_MONOTONIC_RAW:
#endif
		ns = tb_ns(tb64());
		break;
	case CLOCK_PROCESS_CPUTIME_ID:
	case CLOCK_THREAD_CPUTIME_ID: {
		struct tms t;
		times(&t);
		ns = (unsigned long long)(t.tms_utime + t.tms_stime) * (1000000000UL / sysconf(_SC_CLK_TCK));
		break;
	}
	default:
		errno = EINVAL;
		return -1;
	}
	ts->tv_sec = ns / 1000000000ULL;
	ts->tv_nsec = ns % 1000000000ULL;
	return 0;
}

weak_alias(__clock_gettime, clock_gettime);
