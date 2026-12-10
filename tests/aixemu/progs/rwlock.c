/* libpthreads: rwlock + barrier through the private symbols (Task 3 Step 4).
 *
 * The objects are AIX-layout (docs/abi/aixlibc.md § Pthread object layouts;
 * libc/abi/pthread_objects.facts): pthread_rwlock_t 80 B with the static-init
 * flag word[0]=2, pthread_barrier_t 40 B with no static-initializer macro.
 * Hand-declared types; private __aixlibc_pthread_* symbols imported by hand.
 *
 * Checks:
 *  - readers are concurrent: a second rdlock succeeds while one is held;
 *  - writers exclude each other (two writers, a shared in-writer count never
 *    exceeds 1);
 *  - a writer blocks readers (a reader cannot pass while the write lock is
 *    held, and does pass once it is released);
 *  - tryrdlock/trywrlock report EBUSY when held and 0 when free;
 *  - a 3-party barrier releases all three each round: after every round every
 *    thread's pre-barrier work is visible to all (an early release fails).
 *
 * Build and run:
 *   build/aixkit/bin/aix-cc -O2 tests/aixemu/progs/rwlock.c \
 *       -o /tmp/rw build/libc/libc.a
 *   AIXEMU_LIB=build/libc timeout 60 aixemu/aixemu /tmp/rw
 */
#include <errno.h>
typedef unsigned int pthread_t;
typedef struct { long __d[10]; } rwlock_t;  /* 80 B (Task 0) */
typedef struct { long __d[5]; } barrier_t;  /* 40 B (Task 0) */
int __aixlibc_pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
int __aixlibc_pthread_join(pthread_t, void **);
int __aixlibc_pthread_rwlock_init(rwlock_t *, const void *);
int __aixlibc_pthread_rwlock_destroy(rwlock_t *);
int __aixlibc_pthread_rwlock_rdlock(rwlock_t *);
int __aixlibc_pthread_rwlock_wrlock(rwlock_t *);
int __aixlibc_pthread_rwlock_tryrdlock(rwlock_t *);
int __aixlibc_pthread_rwlock_trywrlock(rwlock_t *);
int __aixlibc_pthread_rwlock_unlock(rwlock_t *);
int __aixlibc_pthread_barrier_init(barrier_t *, const void *, unsigned int);
int __aixlibc_pthread_barrier_destroy(barrier_t *);
int __aixlibc_pthread_barrier_wait(barrier_t *);
extern int printf(const char *, ...);
static rwlock_t rw;
static barrier_t br;
static volatile long window;
/* reader concurrency rendezvous */
static volatile int r_hold, r_release, rd_concurrent;
static void *reader_hold(void *arg) {
	(void)arg;
	__aixlibc_pthread_rwlock_rdlock(&rw);
	r_hold = 1;
	/* No iteration fallback: if rdlock wrongly serialised readers, main
	 * would block in its rdlock and a timed-out release here would let it
	 * pass. Hold until main says so; the run's timeout catches a hang. */
	while (!r_release) window = 0;
	__aixlibc_pthread_rwlock_unlock(&rw);
	return 0;
}
/* writer exclusion: two writers, shared in-writer count must stay <= 1 */
static volatile int w_in, wr_excl = 1;
static void *writer(void *arg) {
	(void)arg;
	for (int i = 0; i < 50; i++) {
		__aixlibc_pthread_rwlock_wrlock(&rw);
		w_in++;
		if (w_in != 1) wr_excl = 0;
		for (int j = 0; j < 300; j++) window = j;
		w_in--;
		__aixlibc_pthread_rwlock_unlock(&rw);
	}
	return 0;
}
/* writer blocks readers */
static volatile int rd_attempted, rd_passed, wr_blocks;
static void *reader_blocked(void *arg) {
	(void)arg;
	rd_attempted = 1;
	__aixlibc_pthread_rwlock_rdlock(&rw);
	rd_passed = 1;
	__aixlibc_pthread_rwlock_unlock(&rw);
	return 0;
}
/* barrier: 3 parties, 5 rounds; after each round all work is visible */
static volatile long work[3];
static int barrier_ok = 1;
static void *bwork(void *arg) {
	int i = (long)arg;
	for (int r = 0; r < 5; r++) {
		for (int j = 0; j < (5 - i) * 50000; j++) window = j;  /* stagger */
		work[i]++;
		__aixlibc_pthread_barrier_wait(&br);
		if (!(work[0] == r + 1 && work[1] == r + 1 && work[2] == r + 1))
			barrier_ok = 0;   /* a thread got past before all arrived */
		/* Everyone checks before anyone starts the next round's work. */
		__aixlibc_pthread_barrier_wait(&br);
	}
	return 0;
}
int main(void) {
	pthread_t t[4]; void *r; int ok = 1;
	rw.__d[0] = 2;                 /* PTHREAD_RWLOCK_INITIALIZER's flag word */
	ok &= __aixlibc_pthread_rwlock_init(&rw, 0) == 0 && rw.__d[0] == 2;
	/* readers are concurrent: main rdlocks while a reader holds it. */
	ok &= __aixlibc_pthread_create(&t[0], 0, reader_hold, 0) == 0;
	for (int i = 0; i < 100000000 && !r_hold; i++) window = i;
	ok &= __aixlibc_pthread_rwlock_rdlock(&rw) == 0;   /* must not block */
	rd_concurrent = 1;
	__aixlibc_pthread_rwlock_unlock(&rw);              /* main releases its read lock */
	r_release = 1;
	ok &= __aixlibc_pthread_join(t[0], &r) == 0;
	ok &= rd_concurrent;
	/* writers exclude each other. */
	ok &= __aixlibc_pthread_create(&t[0], 0, writer, 0) == 0;
	ok &= __aixlibc_pthread_create(&t[1], 0, writer, 0) == 0;
	ok &= __aixlibc_pthread_join(t[0], &r) == 0;
	ok &= __aixlibc_pthread_join(t[1], &r) == 0;
	ok &= wr_excl;
	/* a writer blocks readers. */
	ok &= __aixlibc_pthread_rwlock_wrlock(&rw) == 0;
	ok &= __aixlibc_pthread_create(&t[0], 0, reader_blocked, 0) == 0;
	for (int i = 0; i < 100000000 && !rd_attempted; i++) window = i;
	for (int i = 0; i < 2000000; i++) window = i;      /* let it try to pass */
	if (rd_passed) wr_blocks = 0;                      /* got through: bad */
	else wr_blocks = 1;
	ok &= __aixlibc_pthread_rwlock_unlock(&rw) == 0;
	ok &= __aixlibc_pthread_join(t[0], &r) == 0;
	ok &= wr_blocks && rd_passed;                      /* blocked, then passed */
	/* tryrdlock/trywrlock both directions. */
	ok &= __aixlibc_pthread_rwlock_trywrlock(&rw) == 0;      /* free -> write */
	ok &= __aixlibc_pthread_rwlock_tryrdlock(&rw) == EBUSY;  /* write held */
	ok &= __aixlibc_pthread_rwlock_trywrlock(&rw) == EBUSY;  /* write held */
	ok &= __aixlibc_pthread_rwlock_unlock(&rw) == 0;
	ok &= __aixlibc_pthread_rwlock_tryrdlock(&rw) == 0;      /* free -> read */
	ok &= __aixlibc_pthread_rwlock_trywrlock(&rw) == EBUSY;  /* read held */
	ok &= __aixlibc_pthread_rwlock_unlock(&rw) == 0;
	ok &= __aixlibc_pthread_rwlock_destroy(&rw) == 0;
	/* barrier: 3 parties x 5 rounds. */
	ok &= __aixlibc_pthread_barrier_init(&br, 0, 3) == 0;
	for (int i = 0; i < 3; i++) ok &= __aixlibc_pthread_create(&t[i], 0, bwork, (void *)(long)i) == 0;
	for (int i = 0; i < 3; i++) ok &= __aixlibc_pthread_join(t[i], &r) == 0;
	ok &= barrier_ok && work[0] == 5 && work[1] == 5 && work[2] == 5;
	ok &= __aixlibc_pthread_barrier_destroy(&br) == 0;
	printf("%s rwlock (readers=%d excl=%d blocked=%d try=1 barrier=%d)\n",
	       ok ? "OK" : "FAIL", rd_concurrent, wr_excl, wr_blocks, barrier_ok);
	return ok ? 0 : 1;
}
