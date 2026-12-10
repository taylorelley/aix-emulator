/* libpthreads: the full threaded surface through the private symbols.
 *
 * Coverage (Task 3 gate): create/join, mutex stress, once, cond (a waiter
 * proceeds only after the signaler sets the flag, under a mutex), cond
 * broadcast (two waiters, one broadcast wakes both), a timedwait that must
 * time out (past deadline and a future deadline that is never signalled),
 * detach, and per-thread TLS errno. The sync objects are AIX-layout objects
 * (docs/abi/aixlibc.md § Pthread object layouts; libc/abi/pthread_objects.facts):
 * pthread_mutex_t 64 B flag word[1]=2, pthread_once_t 72 B word[5]=2,
 * pthread_cond_t 48 B word[4]=2, pthread_spinlock_t 24 B (no static-init
 * macro). The types are hand-declared here because the module these symbols
 * will move to does not exist until Task 4.
 *
 * Four kernel threads take one shared mutex 10000 times each and increment a
 * counter under it: a lock that does not really exclude gives counter !=
 * 40000, and a lock that never lets go hangs (timeout = FAIL). All four also
 * call pthread_once on one control, so the init routine must run exactly
 * once. trylock and the spinlock are checked single-threaded. The cond
 * sections run real waiters: a cond that wakes without the predicate, never
 * wakes, or wakes the wrong number of waiters fails. The TLS-errno worker
 * calls close(-1); its own errno must be the AIX EBADF value (9,
 * sysroot/abi/macros.facts) while the main thread's errno stays 0.
 *
 * Build and run (private __aixlibc_pthread_* symbols; link the archive
 * directly, as for the Task-1 gate probes):
 *   build/aixkit/bin/aix-cc -O2 tests/aixemu/progs/mutex.c \
 *       -o /tmp/mutex build/libc/libc.a
 *   AIXEMU_LIB=build/libc timeout 60 aixemu/aixemu /tmp/mutex
 */
#include <errno.h>
#include <time.h>
typedef unsigned int pthread_t;
typedef struct { long __d[8]; } mutex_t;   /* 64 B (Task 0) */
typedef struct { long __d[9]; } once_t;    /* 72 B (Task 0) */
typedef struct { long __d[6]; } cond_t;    /* 48 B (Task 0) */
typedef struct { long __d[3]; } spin_t;    /* 24 B (Task 0) */
int __aixlibc_pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
int __aixlibc_pthread_join(pthread_t, void **);
int __aixlibc_pthread_detach(pthread_t);
int __aixlibc_pthread_mutex_init(mutex_t *, const void *);
int __aixlibc_pthread_mutex_lock(mutex_t *);
int __aixlibc_pthread_mutex_unlock(mutex_t *);
int __aixlibc_pthread_mutex_trylock(mutex_t *);
int __aixlibc_pthread_once(once_t *, void (*)(void));
int __aixlibc_pthread_cond_init(cond_t *, const void *);
int __aixlibc_pthread_cond_destroy(cond_t *);
int __aixlibc_pthread_cond_signal(cond_t *);
int __aixlibc_pthread_cond_broadcast(cond_t *);
int __aixlibc_pthread_cond_wait(cond_t *, mutex_t *);
int __aixlibc_pthread_cond_timedwait(cond_t *, mutex_t *, const struct timespec *);
int __aixlibc_pthread_spin_init(spin_t *, int);
int __aixlibc_pthread_spin_lock(spin_t *);
int __aixlibc_pthread_spin_trylock(spin_t *);
int __aixlibc_pthread_spin_unlock(spin_t *);
int __aixlibc_pthread_spin_destroy(spin_t *);
extern int printf(const char *, ...);
static mutex_t mx;
static once_t on;
static spin_t sp;
static mutex_t cmx;
static cond_t cv;
/* volatile + a widened critical section: a plain `counter++` worker is over
 * before the next thread is even created, so an unlocked build of this probe
 * also scores 40000 (measured). Read-write across the window below makes a
 * lock that excludes nothing lose most of the increments instead. */
static volatile long counter;
static volatile long window;
static int once_calls;
static void init_once(void) {
	/* Widened so concurrent callers really overlap: with the once lock
	 * gone this runs more than once (measured: 4 of 4 threads). */
	for (int j = 0; j < 100000; j++) window = j;
	once_calls++;
}
static void *work(void *arg) {
	(void)arg;
	for (int i = 0; i < 10000; i++) {
		__aixlibc_pthread_mutex_lock(&mx);
		long v = counter;                 /* inside the critical section */
		for (int j = 0; j < 300; j++) window = j;
		counter = v + 1;
		__aixlibc_pthread_mutex_unlock(&mx);
	}
	__aixlibc_pthread_once(&on, init_once);
	return 0;
}
/* ---- cond signal: one waiter + one signaler under a mutex ---- */
static volatile int flag;
static volatile int waiter_in;
static int cond_ok = 1;
static void *cond_waiter(void *arg) {
	(void)arg;
	__aixlibc_pthread_mutex_lock(&cmx);
	waiter_in = 1;                  /* signaler waits for this before signaling */
	while (!flag)
		__aixlibc_pthread_cond_wait(&cv, &cmx);
	if (flag != 1) cond_ok = 0;     /* proceeded only with the flag set */
	__aixlibc_pthread_mutex_unlock(&cmx);
	return 0;
}
static void *cond_signaler(void *arg) {
	(void)arg;
	/* Let the waiter reach cond_wait (it releases cmx inside cond_wait). */
	for (int i = 0; i < 100000000 && !waiter_in; i++) window = i;
	for (int j = 0; j < 200000; j++) window = j;  /* waiter is now blocked */
	__aixlibc_pthread_mutex_lock(&cmx);
	flag = 1;
	__aixlibc_pthread_cond_signal(&cv);
	__aixlibc_pthread_mutex_unlock(&cmx);
	return 0;
}
/* ---- cond broadcast: two waiters, one broadcast wakes both ---- */
static volatile int bw_flag, bw_in, bw_count;
static int bw_ok = 1;
static void *bw_waiter(void *arg) {
	(void)arg;
	__aixlibc_pthread_mutex_lock(&cmx);
	bw_in++;
	while (!bw_flag)
		__aixlibc_pthread_cond_wait(&cv, &cmx);
	if (bw_flag != 1) bw_ok = 0;
	bw_count++;
	__aixlibc_pthread_mutex_unlock(&cmx);
	return 0;
}
/* ---- detach: create + detach, the thread runs to completion, no crash ---- */
static volatile long dcount;
static void *detach_work(void *arg) { (void)arg; dcount++; return 0; }
/* ---- TLS errno: the worker's close(-1) sets its own errno, not main's ---- */
static volatile int tls_errno;
static void *errno_work(void *arg) {
	(void)arg;
	int close(int) __asm__("close");
	close(-1);                         /* kernel: errno = EBADF (9) */
	tls_errno = *_Errno();             /* the worker's own errno cell */
	return 0;
}
int main(void) {
	pthread_t t[4]; void *r; int ok = 1;
	mx.__d[1] = 2;                 /* PTHREAD_MUTEX_INITIALIZER's flag word */
	on.__d[5] = 2;                 /* PTHREAD_ONCE_INIT's flag word */
	cv.__d[4] = 2;                 /* PTHREAD_COND_INITIALIZER's flag word */
	ok &= __aixlibc_pthread_mutex_init(&mx, 0) == 0 && mx.__d[1] == 2;
	ok &= __aixlibc_pthread_cond_init(&cv, 0) == 0 && cv.__d[4] == 2;
	ok &= __aixlibc_pthread_mutex_init(&cmx, 0) == 0;
	for (int i = 0; i < 4; i++) ok &= __aixlibc_pthread_create(&t[i], 0, work, 0) == 0;
	for (int i = 0; i < 4; i++) ok &= __aixlibc_pthread_join(t[i], &r) == 0;
	ok &= counter == 40000 && once_calls == 1 && on.__d[5] == 2;
	ok &= __aixlibc_pthread_mutex_trylock(&mx) == 0;        /* free */
	ok &= __aixlibc_pthread_mutex_trylock(&mx) == EBUSY;    /* held */
	ok &= __aixlibc_pthread_mutex_unlock(&mx) == 0;
	ok &= __aixlibc_pthread_spin_init(&sp, 0) == 0;
	ok &= __aixlibc_pthread_spin_lock(&sp) == 0;
	ok &= __aixlibc_pthread_spin_trylock(&sp) == EBUSY;
	ok &= __aixlibc_pthread_spin_unlock(&sp) == 0;
	ok &= __aixlibc_pthread_spin_trylock(&sp) == 0;
	ok &= __aixlibc_pthread_spin_unlock(&sp) == 0;
	ok &= __aixlibc_pthread_spin_destroy(&sp) == 0;
	/* cond signal: the waiter proceeds only after the signaler sets the flag. */
	ok &= __aixlibc_pthread_create(&t[0], 0, cond_signaler, 0) == 0;
	ok &= __aixlibc_pthread_create(&t[1], 0, cond_waiter, 0) == 0;
	ok &= __aixlibc_pthread_join(t[0], &r) == 0;
	ok &= __aixlibc_pthread_join(t[1], &r) == 0;
	ok &= flag == 1 && cond_ok;
	/* cond broadcast: both waiters wake and proceed. */
	flag = 0; bw_flag = 0; bw_in = 0; bw_count = 0;
	ok &= __aixlibc_pthread_create(&t[0], 0, bw_waiter, 0) == 0;
	ok &= __aixlibc_pthread_create(&t[1], 0, bw_waiter, 0) == 0;
	for (int i = 0; i < 100000000 && bw_in < 2; i++) window = i;
	for (int i = 0; i < 200000; i++) window = i;   /* both are now blocked */
	__aixlibc_pthread_mutex_lock(&cmx);
	bw_flag = 1;
	__aixlibc_pthread_cond_broadcast(&cv);
	__aixlibc_pthread_mutex_unlock(&cmx);
	ok &= __aixlibc_pthread_join(t[0], &r) == 0;
	ok &= __aixlibc_pthread_join(t[1], &r) == 0;
	ok &= bw_count == 2 && bw_ok;
	/* timedwait, deadline long past: ETIMEDOUT (AIX 78), mutex re-acquired. */
	struct timespec past; past.tv_sec = 1; past.tv_nsec = 0;
	__aixlibc_pthread_mutex_lock(&cmx);
	int tw = __aixlibc_pthread_cond_timedwait(&cv, &cmx, &past);
	__aixlibc_pthread_mutex_unlock(&cmx);
	ok &= tw == ETIMEDOUT;
	/* timedwait, a real future deadline that is never signalled: the futex
	 * poll must time out (ETIMEDOUT), not hang. */
	struct timespec soon;
	clock_gettime(CLOCK_REALTIME, &soon);
	soon.tv_nsec += 50000000;          /* +50 ms */
	if (soon.tv_nsec >= 1000000000L) { soon.tv_sec++; soon.tv_nsec -= 1000000000L; }
	__aixlibc_pthread_mutex_lock(&cmx);
	int tw2 = __aixlibc_pthread_cond_timedwait(&cv, &cmx, &soon);
	__aixlibc_pthread_mutex_unlock(&cmx);
	ok &= tw2 == ETIMEDOUT;
	ok &= __aixlibc_pthread_cond_destroy(&cv) == 0;
	/* detach: the thread must run and finish without crashing. */
	pthread_t dt;
	ok &= __aixlibc_pthread_create(&dt, 0, detach_work, 0) == 0;
	ok &= __aixlibc_pthread_detach(dt) == 0;
	for (int i = 0; i < 100000000 && !dcount; i++) window = i;
	ok &= dcount == 1;
	/* TLS errno: the worker's close(-1) -> its errno is AIX EBADF (9); the
	 * main thread's errno stays 0 (the kernel wrote the worker's cell). */
	errno = 0;
	pthread_t et;
	ok &= __aixlibc_pthread_create(&et, 0, errno_work, 0) == 0;
	ok &= __aixlibc_pthread_join(et, &r) == 0;
	int tls = (tls_errno == 9 && errno == 0);   /* 9 = AIX EBADF (macros.facts) */
	ok &= tls;
	int cond = cond_ok && bw_ok && bw_count == 2 && tw == ETIMEDOUT && tw2 == ETIMEDOUT;
	printf("%s mutex (counter=%ld once=%d cond=%d tls=%d)\n",
	       ok ? "OK" : "FAIL", counter, once_calls, cond, tls);
	return ok ? 0 : 1;
}
