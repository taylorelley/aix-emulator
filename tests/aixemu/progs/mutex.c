/* libpthreads: mutex/once/spinlock stress through the private symbols.
 *
 * The sync objects are AIX-layout objects (docs/abi/aixlibc.md § Pthread
 * object layouts; libc/abi/pthread_objects.facts): pthread_mutex_t 64 B with
 * the static-init flag word[1]=2, pthread_once_t 72 B with word[5]=2,
 * pthread_spinlock_t 24 B (the reference headers have no static-initializer
 * macro for it). The types are hand-declared here because the module these
 * symbols will move to does not exist until Task 4.
 *
 * Four kernel threads take one shared mutex 10000 times each and increment a
 * counter under it: a lock that does not really exclude gives counter !=
 * 40000, and a lock that never lets go hangs (timeout = FAIL). All four also
 * call pthread_once on one control, so the init routine must run exactly
 * once. trylock and the spinlock are checked single-threaded.
 *
 * Build and run (private __aixlibc_pthread_* symbols; link the archive
 * directly, as for the Task-1 gate probes):
 *   build/aixkit/bin/aix-cc -O2 tests/aixemu/progs/mutex.c \
 *       -o /tmp/mutex build/libc/libc.a
 *   AIXEMU_LIB=build/libc timeout 60 aixemu/aixemu /tmp/mutex
 */
#include <errno.h>
typedef unsigned int pthread_t;
typedef struct { long __d[8]; } mutex_t;   /* 64 B (Task 0) */
typedef struct { long __d[9]; } once_t;    /* 72 B (Task 0) */
typedef struct { long __d[3]; } spin_t;    /* 24 B (Task 0) */
int __aixlibc_pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
int __aixlibc_pthread_join(pthread_t, void **);
int __aixlibc_pthread_mutex_init(mutex_t *, const void *);
int __aixlibc_pthread_mutex_lock(mutex_t *);
int __aixlibc_pthread_mutex_unlock(mutex_t *);
int __aixlibc_pthread_mutex_trylock(mutex_t *);
int __aixlibc_pthread_once(once_t *, void (*)(void));
int __aixlibc_pthread_spin_init(spin_t *, int);
int __aixlibc_pthread_spin_lock(spin_t *);
int __aixlibc_pthread_spin_trylock(spin_t *);
int __aixlibc_pthread_spin_unlock(spin_t *);
int __aixlibc_pthread_spin_destroy(spin_t *);
extern int printf(const char *, ...);
static mutex_t mx;
static once_t on;
static spin_t sp;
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
int main(void) {
	pthread_t t[4]; void *r; int ok = 1;
	mx.__d[1] = 2;                 /* PTHREAD_MUTEX_INITIALIZER's flag word */
	on.__d[5] = 2;                 /* PTHREAD_ONCE_INIT's flag word */
	ok &= __aixlibc_pthread_mutex_init(&mx, 0) == 0 && mx.__d[1] == 2;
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
	printf("%s mutex (counter=%ld once=%d)\n", ok ? "OK" : "FAIL", counter, once_calls);
	return ok ? 0 : 1;
}