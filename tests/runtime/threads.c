/* libpthreads: thread create/join, then a mutex and once stress.
 *
 * The sync objects are hand-declared AIX-layout objects: the sizes and the
 * static-initializer flag words are measured facts (libc/abi/pthread_objects.facts,
 * docs/abi/aixlibc.md § Pthread object layouts) -- pthread_mutex_t 64 B,
 * pthread_once_t 72 B whose PTHREAD_ONCE_INIT sets word[5] to 2. The public
 * names come from -lpthreads: on the VM that is IBM's libpthreads, and once
 * aixlibc exports them (Task 4) this is the same test against ours. */
extern int printf(const char *, ...);
typedef unsigned int pthread_t;
typedef struct { long __d[8]; } pthread_mutex_t;
typedef struct { long __d[9]; } pthread_once_t;
extern int pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
extern int pthread_join(pthread_t, void **);
extern int pthread_mutex_init(pthread_mutex_t *, const void *);
extern int pthread_mutex_lock(pthread_mutex_t *);
extern int pthread_mutex_unlock(pthread_mutex_t *);
extern int pthread_once(pthread_once_t *, void (*)(void));
static long counter;
static volatile long mcount;
static pthread_mutex_t mx;
static pthread_once_t on;
static int once_calls;
static void init_once(void) { once_calls++; }
static void *work(void *arg) { counter += (long)arg; return (void *)(long)arg; }
static void *lockwork(void *arg) {
	(void)arg;
	for (int i = 0; i < 10000; i++) {
		pthread_mutex_lock(&mx);
		mcount++;
		pthread_mutex_unlock(&mx);
	}
	pthread_once(&on, init_once);
	return 0;
}
int main(void) {
	pthread_t t[4]; void *r; int ok = 1;
	for (long i = 0; i < 4; i++) ok &= pthread_create(&t[i], 0, work, (void *)i) == 0;
	for (int i = 0; i < 4; i++) ok &= pthread_join(t[i], &r) == 0 && (long)r == i;
	ok &= counter == 6;
	on.__d[5] = 2;                 /* PTHREAD_ONCE_INIT's flag word */
	ok &= pthread_mutex_init(&mx, 0) == 0;
	for (int i = 0; i < 4; i++) ok &= pthread_create(&t[i], 0, lockwork, 0) == 0;
	for (int i = 0; i < 4; i++) ok &= pthread_join(t[i], &r) == 0;
	ok &= mcount == 40000 && once_calls == 1;
	printf("%s threads (counter=%ld mutex=%ld once=%d)\n", ok ? "OK" : "FAIL",
	       counter, mcount, once_calls);
	return ok ? 0 : 1;
}
