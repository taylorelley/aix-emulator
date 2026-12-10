/* libpthreads: the full threaded test against the public API.
 *
 * create/join, a mutex+once stress, a cond (one waiter and one signaler: the
 * waiter proceeds only after the signaler has set the flag, under a mutex), a
 * detach, a per-thread TLS errno check, a td put/reuse churn (the threads
 * flake: see churn_work), and a detached-thread reclaim stress
 * (see below). The sync objects are hand-declared
 * AIX-layout objects: the sizes and the static-initializer flag words are
 * measured facts (libc/abi/pthread_objects.facts, docs/abi/aixlibc.md § Pthread
 * object layouts) -- pthread_mutex_t 64 B, pthread_once_t 72 B whose
 * PTHREAD_ONCE_INIT sets word[5] to 2, pthread_cond_t 48 B. The public names
 * come from -lpthreads: on the VM that is IBM's libpthreads, and once aixlibc
 * exports them (Task 4) this is the same test against ours.
 *
 * The mutex critical section is widened (read-counter / spin / write-counter)
 * so an unlocked build loses increments and fails the 40000 check, the same
 * way tests/aixemu/progs/mutex.c does. The TLS-errno worker calls close(-1);
 * its own errno must be the AIX EBADF value (9, sysroot/abi/macros.facts) while
 * the main thread's errno stays 0.
 *
 * Built by tests/runtime/build.sh; run on the VM (run-on-aix.sh) and, from
 * Task 5, under aixemu against aixlibc.
 *
 * The reclaim stress (last section): every thread that futex-waits owns a
 * private wake pipe (2 fds); a detached td is recycled when it exits, and
 * recycling closes the pipes. If reclaim is broken, every detached thread
 * leaks its pipe, so the stress lowers RLIMIT_NOFILE (AIX 7: 7) and meets 64
 * threads at a barrier -- all but the last futex-wait, so each creates its
 * wake pipe; only ~30 pipes fit under the lowered limit. With reclaim broken
 * the leaked pipes keep the fd table exhausted and the probe pipe() can
 * never succeed; with reclaim working every pipe is closed as its thread
 * exits and the probe succeeds. The check is portable: IBM's libpthreads on
 * the VM leaks no fds either, so the probe passes there too. */
extern int printf(const char *, ...);
extern int *_Errno(void);
extern int setrlimit64(int, unsigned long *);   /* AIX RLIMIT_NOFILE = 7 */
extern int pipe(int *);
int close(int);
typedef unsigned int pthread_t;
typedef struct { long __d[8]; } pthread_mutex_t;   /* 64 B (Task 0) */
typedef struct { long __d[9]; } pthread_once_t;    /* 72 B (Task 0) */
typedef struct { long __d[6]; } pthread_cond_t;    /* 48 B (Task 0) */
typedef struct { long __d[5]; } pthread_barrier_t; /* 40 B (facts) */
extern int pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
extern int pthread_join(pthread_t, void **);
extern int pthread_detach(pthread_t);
extern int pthread_mutex_init(pthread_mutex_t *, const void *);
extern int pthread_mutex_lock(pthread_mutex_t *);
extern int pthread_mutex_unlock(pthread_mutex_t *);
extern int pthread_once(pthread_once_t *, void (*)(void));
extern int pthread_cond_init(pthread_cond_t *, const void *);
extern int pthread_cond_destroy(pthread_cond_t *);
extern int pthread_cond_signal(pthread_cond_t *);
extern int pthread_cond_wait(pthread_cond_t *, pthread_mutex_t *);
extern int pthread_barrier_init(pthread_barrier_t *, const void *, unsigned int);
extern int pthread_barrier_wait(pthread_barrier_t *);
static long counter;
static volatile long mcount;
static volatile long window;
static pthread_mutex_t mx;
static pthread_once_t on;
static pthread_mutex_t cmx;
static pthread_cond_t cv;
static int once_calls;
static void init_once(void) {
	/* Widened so concurrent callers really overlap. */
	for (int j = 0; j < 100000; j++) window = j;
	once_calls++;
}
/* The four workers run concurrently: the add must be atomic. */
static void *work(void *arg) {
	__atomic_fetch_add(&counter, (long)arg, __ATOMIC_SEQ_CST);
	return (void *)(long)arg;
}
static void *lockwork(void *arg) {
	(void)arg;
	for (int i = 0; i < 10000; i++) {
		pthread_mutex_lock(&mx);
		long v = mcount;                 /* inside the critical section */
		for (int j = 0; j < 300; j++) window = j;
		mcount = v + 1;
		pthread_mutex_unlock(&mx);
	}
	pthread_once(&on, init_once);
	return 0;
}
/* ---- cond: the waiter proceeds only after the signaler sets the flag ---- */
static volatile int flag;
static volatile int waiter_in;
static int cond_ok = 1;
static void *cond_waiter(void *arg) {
	(void)arg;
	pthread_mutex_lock(&cmx);
	waiter_in = 1;                  /* the signaler waits for this */
	while (!flag)
		pthread_cond_wait(&cv, &cmx);
	if (flag != 1) cond_ok = 0;     /* proceeded only with the flag set */
	pthread_mutex_unlock(&cmx);
	return 0;
}
static void *cond_signaler(void *arg) {
	(void)arg;
	for (int i = 0; i < 100000000 && !waiter_in; i++) window = i;
	for (int j = 0; j < 200000; j++) window = j;  /* the waiter is now blocked */
	pthread_mutex_lock(&cmx);
	flag = 1;
	pthread_cond_signal(&cv);
	pthread_mutex_unlock(&cmx);
	return 0;
}
/* ---- detach: create + detach, the thread runs to completion, no crash ---- */
static volatile long dcount;
static void *detach_work(void *arg) { (void)arg; dcount++; return 0; }
/* ---- TLS errno: the worker's close(-1) sets its own errno, not main's ---- */
static volatile int tls_errno;
static void *errno_work(void *arg) {
	(void)arg;
	close(-1);                         /* kernel: errno = EBADF (9) */
	tls_errno = *_Errno();             /* the worker's own errno cell */
	return 0;
}
/* ---- recycle stress: the put/reuse race (the threads flake). A thread that
 * exits as fast as possible is joined (or detached) immediately, and the next
 * create reuses the td the previous exit path just put -- while the exited
 * thread may still be running its exit tail on its stack. If reuse releases
 * the stack before the old owner is gone, the new thread runs on the old
 * owner's live stack and the two corrupt each other's frames (observed:
 * SIGILL at pc 0). Churn the race hard: every iteration is one opportunity.
 * ---- */
static volatile long churn_done;
static void *churn_work(void *arg) {
	/* Detached churners overlap: a plain ++ could lose a count. */
	__atomic_fetch_add(&churn_done, 1, __ATOMIC_SEQ_CST);
	return arg;
}
/* ---- reclaim: see the header comment. 64 threads meet at the barrier;
 * all but the last futex-wait (creating a wake pipe) and are detached, so
 * every exit path must recycle its td and close the pipe. ---- */
#define RCL_N 64
static pthread_barrier_t rb;
static pthread_mutex_t rmx;
static volatile long rdone;
static void *reclaim_work(void *arg) {
	(void)arg;
	pthread_barrier_wait(&rb);   /* the last arriver releases; others wait */
	pthread_mutex_lock(&rmx);
	rdone++;
	pthread_mutex_unlock(&rmx);
	return 0;
}
int main(void) {
	pthread_t t[4]; void *r; int ok = 1;
	on.__d[5] = 2;                 /* PTHREAD_ONCE_INIT's flag word */
	ok &= pthread_mutex_init(&mx, 0) == 0;
	ok &= pthread_mutex_init(&cmx, 0) == 0;
	ok &= pthread_cond_init(&cv, 0) == 0;
	for (long i = 0; i < 4; i++) ok &= pthread_create(&t[i], 0, work, (void *)i) == 0;
	for (int i = 0; i < 4; i++) ok &= pthread_join(t[i], &r) == 0 && (long)r == i;
	ok &= counter == 6;
	for (int i = 0; i < 4; i++) ok &= pthread_create(&t[i], 0, lockwork, 0) == 0;
	for (int i = 0; i < 4; i++) ok &= pthread_join(t[i], &r) == 0;
	ok &= mcount == 40000 && once_calls == 1;
	/* cond: the waiter proceeds only after the signaler sets the flag. */
	ok &= pthread_create(&t[0], 0, cond_signaler, 0) == 0;
	ok &= pthread_create(&t[1], 0, cond_waiter, 0) == 0;
	ok &= pthread_join(t[0], &r) == 0;
	ok &= pthread_join(t[1], &r) == 0;
	int cond = (flag == 1 && cond_ok);
	ok &= cond;
	ok &= pthread_cond_destroy(&cv) == 0;
	/* detach: the thread must run and finish without crashing. */
	pthread_t dt;
	ok &= pthread_create(&dt, 0, detach_work, 0) == 0;
	ok &= pthread_detach(dt) == 0;
	for (int i = 0; i < 100000000 && !dcount; i++) window = i;
	int detach = (dcount == 1);
	ok &= detach;
	/* TLS errno: the worker's close(-1) -> its errno is AIX EBADF (9); the
	 * main thread's errno stays 0 (the kernel wrote the worker's cell). */
	*_Errno() = 0;
	pthread_t et;
	ok &= pthread_create(&et, 0, errno_work, 0) == 0;
	ok &= pthread_join(et, &r) == 0;
	int tls = (tls_errno == 9 && *_Errno() == 0);   /* 9 = AIX EBADF (macros.facts) */
	ok &= tls;
	/* recycle: churn the put/reuse race (see churn_work). Join churn: each
 	 * join puts the td while its thread may still be in its exit tail, and
 	 * the next create reuses it. Detach churn: the thread self-reclaims on
 	 * exit and the next create reuses it -- same race, self-put side.
 	 * Kernel-thread-id budget: ids never recycle (aixemu MAXT=1024); the
 	 * churn adds ~600 creations and the reclaim stress below 64, so the
 	 * test sits at ~700/1024 -- raising these counts could hit EAGAIN. */
	int recycle = 1;
	for (int i = 0; i < 400; i++) {
		pthread_t t0; void *r0;
		recycle &= pthread_create(&t0, 0, churn_work, (void *)(long)i) == 0;
		recycle &= pthread_join(t0, &r0) == 0 && (long)r0 == i;
	}
	for (int i = 0; i < 200; i++) {
		pthread_t t0;
		recycle &= pthread_create(&t0, 0, churn_work, 0) == 0;
		recycle &= pthread_detach(t0) == 0;
	}
	for (int i = 0; i < 100000000
	     && __atomic_load_n(&churn_done, __ATOMIC_SEQ_CST) < 600; i++) window = i;
	recycle &= (__atomic_load_n(&churn_done, __ATOMIC_SEQ_CST) == 600);
	ok &= recycle;
	/* reclaim: with NOFILE lowered to 64, the barrier stress leaks ~30 wake
	 * pipes when detached reclaim is broken; the fd table then stays
	 * exhausted and probe pipe() never succeeds. Working reclaim closes
	 * every pipe as its thread exits, so the probe succeeds promptly (the
	 * bounded retry covers threads still in their exit path). */
	int reclaim = 1;
	{
		unsigned long rl[2] = {64, 64};
		reclaim &= setrlimit64(7, rl) == 0;    /* AIX RLIMIT_NOFILE = 7 */
		reclaim &= pthread_barrier_init(&rb, 0, RCL_N) == 0;
		reclaim &= pthread_mutex_init(&rmx, 0) == 0;
		pthread_t rt[RCL_N];
		int started = 1;
		for (int i = 0; i < RCL_N; i++) {
			started &= pthread_create(&rt[i], 0, reclaim_work, 0) == 0;
			started &= pthread_detach(rt[i]) == 0;
		}
		if (started) {
			while (rdone < RCL_N) ;
			int got = 0;
			for (long i = 0; i < 1000000 && !got; i++) {
				int p[2];
				if (pipe(p) == 0) { got = 1; close(p[0]); close(p[1]); }
			}
			reclaim &= got;
		} else {
			reclaim = 0;
		}
	}
	ok &= reclaim;
	printf("%s threads (counter=%ld mutex=%ld once=%d cond=%d detach=%d tls=%d recycle=%d reclaim=%d)\n",
	       ok ? "OK" : "FAIL", counter, mcount, once_calls, cond, detach, tls, recycle, reclaim);
	return ok ? 0 : 1;
}
