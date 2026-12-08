/* libpthreads: the full threaded test against the public API.
 *
 * create/join, a mutex+once stress, a cond (one waiter and one signaler: the
 * waiter proceeds only after the signaler has set the flag, under a mutex), a
 * detach, and a per-thread TLS errno check. The sync objects are hand-declared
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
 * Task 5, under aixemu against aixlibc. */
extern int printf(const char *, ...);
extern int *_Errno(void);
int close(int);
typedef unsigned int pthread_t;
typedef struct { long __d[8]; } pthread_mutex_t;   /* 64 B (Task 0) */
typedef struct { long __d[9]; } pthread_once_t;    /* 72 B (Task 0) */
typedef struct { long __d[6]; } pthread_cond_t;    /* 48 B (Task 0) */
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
static void *work(void *arg) { counter += (long)arg; return (void *)(long)arg; }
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
	printf("%s threads (counter=%ld mutex=%ld once=%d cond=%d detach=%d tls=%d)\n",
	       ok ? "OK" : "FAIL", counter, mcount, once_calls, cond, detach, tls);
	return ok ? 0 : 1;
}
