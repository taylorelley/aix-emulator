/* kstack: AIX default pthread stack size probe (VM verification).
 *
 * Purpose: our libc defaults worker stacks to TD_STACK = 256 KiB
 * (libc/src/aix/aix_td.h, marked *(assumed)* in docs/abi/aixlibc.md).
 * This probe measures AIX's real default with IBM libpthreads:
 *   (a) accessor oracle: pthread_attr_init + pthread_attr_getstacksize
 *       (default attr), pthread_attr_getstack, a set/get round trip, and
 *       pthread_getattr_np(pthread_self()) INSIDE a thread created with a
 *       NULL attr -- the actual stack size of a default-created thread.
 *   (b) empirical cross-check: a thread created with a NULL attr touches a
 *       stack-resident buffer of N bytes (argv[1]); the largest N that
 *       survives bounds the real default from below. A too-large N faults
 *       (SIGSEGV kills the process; no SURVIVED line, rc=139).
 *
 * Linked against the IBM libpthreads archive (shr_xpg5_64.o resolves at
 * load time from /usr/lib on the VM -- no LIBPATH needed). The public
 * entry points are hand-declared (module ABI: pthread_t unsigned int,
 * pthread_attr_t void *; attr entry points take pthread_attr_t *).
 *
 * Never hangs: the only waits are pthread_join on threads that do bounded
 * work (attribute reads + a page-strided buffer touch); a stack overflow
 * terminates the process via SIGSEGV rather than hanging. All output from
 * main (the worker only stores globals), unbuffered.
 *
 * Build (IBM libpthreads from the kit sysroot; -lpthreads records the
 * runtime import from libpthreads.a(shr_xpg5_64.o)):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/kstack.c -lpthreads \
 *       -o /tmp/kstack
 * Run on the AIX VM (no LIBPATH -- IBM libpthreads from /usr/lib):
 *   /tmp/kstack          # accessor oracle mode
 *   /tmp/kstack 262144   # empirical mode: touch 256 KiB of worker stack
 * Expected: "OK kstack (...)" + measured sizes in oracle mode;
 * "SURVIVED <N>" in empirical mode (absent => the stack was too small).
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned int pthread_t;
typedef void *pthread_attr_t;

extern int pthread_create(pthread_t *, const pthread_attr_t *,
    void *(*)(void *), void *);
extern int pthread_join(pthread_t, void **);
extern pthread_t pthread_self(void);
extern int pthread_attr_init(pthread_attr_t *);
extern int pthread_attr_destroy(pthread_attr_t *);
extern int pthread_attr_setstacksize(pthread_attr_t *, unsigned long);
extern int pthread_attr_getstacksize(const pthread_attr_t *, unsigned long *);
extern int pthread_attr_getstack(const pthread_attr_t *, void **,
    unsigned long *);
extern int pthread_getattr_np(pthread_t, pthread_attr_t *);

/* Results stored by the worker, printed by main. */
static volatile unsigned long np_stacksize;
static volatile void *np_stackaddr;
static volatile int np_done;
static volatile long sink;      /* empirical proof the touches ran */

/* Oracle worker: read the REAL attr of a NULL-attr-created thread. */
static void *oracle_worker(void *arg)
{
	pthread_attr_t attr = 0;
	void *addr = 0;
	unsigned long size = 0;
	(void)arg;
	if (pthread_getattr_np(pthread_self(), &attr) == 0 && attr != 0) {
		if (pthread_attr_getstacksize(&attr, &size) == 0)
			np_stacksize = size;
		if (pthread_attr_getstack(&attr, &addr, &size) == 0)
			np_stackaddr = addr;
		pthread_attr_destroy(&attr);
	}
	np_done = 1;
	return 0;
}

/* Empirical worker: touch `touch_n` bytes of stack-resident memory, page
 * by page, plus the first and last byte. The buffer is a VOLATILE VLA so
 * -O1 cannot eliminate the stores (a dead local array would be optimized
 * away and measure nothing); every page write is a real store. No printing
 * (printf would add its own frame to the measurement). A stack too small
 * for the buffer faults here (SIGSEGV). */
static void *touch_worker(void *arg)
{
	long n = (long)arg;
	long acc = 0;
	{
		volatile char big[n];   /* reserved from the stack */
		for (long i = 0; i < n; i += 4096)
			big[i] = (char)i;
		big[0] = 1;
		big[n - 1] = 2;
		acc += big[0];
		acc += big[n - 1];
	}
	sink = acc;
	np_done = 1;
	return 0;
}

int main(int argc, char **argv)
{
	setvbuf(stdout, 0, _IONBF, 0);
	int ok = 1;

/* The header-derived minimum for 64-bit non-D7 is 2*PAGESIZE*2 = 16384
 * (sysroot pthread.h); the probe observes the real rejection via
 * setstacksize(16) below rather than printing a compile-time constant. */

	if (argc > 1) {
		/* ---- empirical mode: kstack N ---- */
		long n = strtol(argv[1], 0, 0);
		pthread_t t;
		np_done = 0;
		sink = 0;
		if (n <= 0) {
			printf("FAIL empirical: n must be > 0\n");
			return 1;
		}
		printf("MODE emp N=%ld\n", n);
		if (pthread_create(&t, 0, touch_worker, (void *)n) != 0) {
			printf("FAIL empirical: pthread_create failed errno=%d\n",
			       errno);
			return 1;
		}
		if (pthread_join(t, 0) != 0) {
			printf("FAIL empirical: pthread_join failed errno=%d\n",
			       errno);
			return 1;
		}
		printf("SURVIVED N=%ld (touch ok, np_done=%d sink=%ld)\n", n, np_done,
		       sink);
		return 0;
	}

	/* ---- oracle mode: kstack (no args) ---- */
	{
		pthread_attr_t attr = 0;
		void *addr = 0;
		unsigned long size = 0;
		int r = pthread_attr_init(&attr);
		int e = errno;
		printf("attr_init: r=%d errno=%d attr=%p\n", r, e, attr);
		ok &= r == 0 && attr != 0;
		if (ok) {
			size = 0;
			r = pthread_attr_getstacksize(&attr, &size);
			e = errno;
			printf("default-attr getstacksize: r=%d errno=%d size=%lu\n",
			       r, e, size);
			ok &= r == 0 && size > 0;
			addr = 0;
			size = 0;
			r = pthread_attr_getstack(&attr, &addr, &size);
			e = errno;
			printf("default-attr getstack: r=%d errno=%d addr=%p size=%lu\n",
			       r, e, addr, size);
		}
		/* set/get round trip: 1 MiB */
		{
			unsigned long want = 1048576, got = 0;
			r = pthread_attr_setstacksize(&attr, want);
			e = errno;
			printf("setstacksize(1MiB): r=%d errno=%d\n", r, e);
			r = pthread_attr_getstacksize(&attr, &got);
			e = errno;
			printf("getstacksize after set: r=%d errno=%d got=%lu (want %lu)\n",
			       r, e, got, want);
			ok &= r == 0 && got == want;
		}
		/* below-minimum rejection */
		{
			r = pthread_attr_setstacksize(&attr, 16);
			e = errno;
			printf("setstacksize(16): r=%d errno=%d (EINVAL=%d)\n", r, e,
			       EINVAL);
			ok &= r == EINVAL;
		}
		pthread_attr_destroy(&attr);
	}

	/* the real default of a NULL-attr-created thread, from inside it */
	{
		pthread_t t;
		np_done = 0;
		np_stacksize = 0;
		np_stackaddr = 0;
		if (pthread_create(&t, 0, oracle_worker, 0) != 0) {
			printf("FAIL oracle: pthread_create failed errno=%d\n",
			       errno);
			ok = 0;
		} else if (pthread_join(t, 0) != 0) {
			printf("FAIL oracle: pthread_join failed errno=%d\n", errno);
			ok = 0;
		} else {
			printf("NULL-attr thread getattr_np: done=%d stacksize=%lu "
			       "stackaddr=%p\n", np_done, np_stacksize, np_stackaddr);
			ok &= np_done && np_stacksize > 0;
		}
	}

	printf("%s kstack (see FACT lines above; TD_STACK assumed 262144)\n",
	       ok ? "OK" : "FAIL");
	return ok ? 0 : 1;
}