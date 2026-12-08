/* libpthreads: thread create/join (exercises the thread-start path). */
extern int printf(const char *, ...);
typedef unsigned int pthread_t;
extern int pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
extern int pthread_join(pthread_t, void **);
static long counter;
static void *work(void *arg) { counter += (long)arg; return (void *)(long)arg; }
int main(void) {
	pthread_t t[4]; int ok = 1;
	for (long i = 0; i < 4; i++) ok &= pthread_create(&t[i], 0, work, (void *)i) == 0;
	for (int i = 0; i < 4; i++) { void *r; ok &= pthread_join(t[i], &r) == 0 && (long)r == i; }
	ok &= counter == 6;
	printf("%s threads (counter=%ld)\n", ok ? "OK" : "FAIL", counter);
	return ok ? 0 : 1;
}
