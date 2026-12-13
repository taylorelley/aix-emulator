/* libpthreads: attr objects, cancel state, and sigmask through the public
 * API -- the units the runtime threads test does not cover (Task 4 gate).
 *
 * Coverage: attr init/get/set round-trips, the PTHREAD_STACK_MIN (16384,
 * sysroot/abi/macros.facts) rejection, detachstate round-trip,
 * create-with-attr (joinable, custom stack, return value through join),
 * create-detached-via-attr (runs to completion, no join), attr destroy,
 * setcancelstate old-state (inert in v1: no cancellation exists),
 * testcancel, and a sigmask block/old/restore round-trip checking the
 * SIGUSR1 bit (signal 30 = bit 29 of word 0, docs/abi/aixemu.md).
 *
 * Public types by hand (the module ABI; docs/abi/aixlibc.md §
 * libpthreads.a(shr_xpg5_64.o)): pthread_t unsigned int, pthread_attr_t
 * void * -- and the attr entry points take pthread_attr_t *, a slot
 * holding the handle (AIX usage: pthread_attr_init(&attr);
 * pthread_create(&t, &attr, ...)). sigset is 4 words.
 *
 * Build and run (the module archive; -L first so the link resolves
 * against ours, and libc.a given explicitly):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/attr-cancel.c \
 *       -o /tmp/attr-cancel -Lbuild/libc -lpthreads build/libc/libc.a
 *   AIXEMU_LIB=build/libc timeout 60 aixemu/aixemu /tmp/attr-cancel
 */
extern int printf(const char *, ...);
typedef unsigned int pthread_t;
typedef void *pthread_attr_t;
struct sigset_probe { unsigned long bits[4]; };
extern int pthread_create(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
extern int pthread_join(pthread_t, void **);
extern int pthread_attr_init(pthread_attr_t *);
extern int pthread_attr_destroy(pthread_attr_t *);
extern int pthread_attr_setstacksize(pthread_attr_t *, unsigned long);
extern int pthread_attr_getstacksize(const pthread_attr_t *, unsigned long *);
extern int pthread_attr_setdetachstate(pthread_attr_t *, int);
extern int pthread_attr_getdetachstate(const pthread_attr_t *, int *);
extern int pthread_setcancelstate(int, int *);
extern void pthread_testcancel(void);
extern int pthread_sigmask(int, const struct sigset_probe *, struct sigset_probe *);
#define SIG_BLOCK 0
#define SIG_SETMASK 2
#define SIGUSR1 30

static volatile long ran;
static void *worker(void *arg) { ran = (long)arg; return (void *)42; }
static volatile long dcount;
static void *dwork(void *arg) { (void)arg; dcount++; return 0; }

int main(void)
{
	int ok = 1;
	/* attr: init, stacksize round-trip, minimum rejected, detachstate */
	pthread_attr_t attr = 0;
	ok &= pthread_attr_init(&attr) == 0 && attr != 0;
	unsigned long ss = 0;
	ok &= pthread_attr_getstacksize(&attr, &ss) == 0 && ss > 0;
	ok &= pthread_attr_setstacksize(&attr, 65536) == 0;
	ok &= pthread_attr_getstacksize(&attr, &ss) == 0 && ss == 65536;
	ok &= pthread_attr_setstacksize(&attr, 16) != 0;   /* < PTHREAD_STACK_MIN 16384 */
	int ds = -1;
	ok &= pthread_attr_getdetachstate(&attr, &ds) == 0 && ds == 0;
	ok &= pthread_attr_setdetachstate(&attr, 1) == 0;
	ok &= pthread_attr_getdetachstate(&attr, &ds) == 0 && ds == 1;
	ok &= pthread_attr_setdetachstate(&attr, 0) == 0;
	/* create with attr: joinable, custom stack */
	pthread_t t; void *r;
	ok &= pthread_create(&t, &attr, worker, (void *)42) == 0;
	ok &= pthread_join(t, &r) == 0 && (long)r == 42 && ran == 42;
	/* create detached via attr: runs to completion without join */
	pthread_attr_t da = 0;
	ok &= pthread_attr_init(&da) == 0;
	ok &= pthread_attr_setdetachstate(&da, 1) == 0;
	ok &= pthread_create(&t, &da, dwork, 0) == 0;
	for (long i = 0; i < 100000000 && !dcount; i++) ;
	ok &= dcount == 1;
	ok &= pthread_attr_destroy(&da) == 0 && da == 0;
	ok &= pthread_attr_destroy(&attr) == 0 && attr == 0;
	/* cancel state: inert in v1 (no cancellation exists) */
	int old = -1;
	/* AIX PTHREAD_CANCEL_ENABLE is 1 (sysroot/abi/macros.facts) */
	ok &= pthread_setcancelstate(1, &old) == 0 && old == 1;
	ok &= pthread_setcancelstate(0, 0) == 0;
	pthread_testcancel();
	/* sigmask: set mask to {SIGUSR1}, then BLOCK the same set: the old mask
	 * now shows SIGUSR1 blocked; restore. */
	struct sigset_probe s1 = {{0, 0, 0, 0}}, s2 = {{0, 0, 0, 0}}, s3 = {{0, 0, 0, 0}};
	s1.bits[0] = 1UL << (SIGUSR1 - 1);
	ok &= pthread_sigmask(SIG_SETMASK, &s1, &s2) == 0;
	ok &= pthread_sigmask(SIG_BLOCK, &s1, &s3) == 0;
	ok &= (s3.bits[0] >> (SIGUSR1 - 1)) & 1;
	ok &= pthread_sigmask(SIG_SETMASK, &s2, 0) == 0;
	printf("%s attr-cancel (stack=%ld cancel=%d sig=%d)\n", ok ? "OK" : "FAIL",
	       ss, old, (int)((s3.bits[0] >> (SIGUSR1 - 1)) & 1));
	return ok ? 0 : 1;
}
