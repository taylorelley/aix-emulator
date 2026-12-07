/* libpthreads: thread create/join and a mutex (exercises the pthread init path). */
#define _THREAD_SAFE 1
extern int printf(const char *, ...);
typedef unsigned int pthread_t;
typedef struct { long __d[8]; } pthread_mutex_t;     /* 64 bytes: measured in sysroot/abi/core.facts */
extern int pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
extern int pthread_join(pthread_t, void **);
extern int pthread_mutex_init(pthread_mutex_t *, const void *);
extern int pthread_mutex_lock(pthread_mutex_t *);
extern int pthread_mutex_unlock(pthread_mutex_t *);
static pthread_mutex_t m; static long counter;
static void *work(void *arg) {
    for (int i = 0; i < 10000; i++) { pthread_mutex_lock(&m); counter++; pthread_mutex_unlock(&m); }
    return arg;
}
int main(void) {
    pthread_t t[4]; int ok = pthread_mutex_init(&m, 0) == 0;
    for (long i = 0; i < 4; i++) ok &= pthread_create(&t[i], 0, work, (void *)i) == 0;
    for (int i = 0; i < 4; i++) { void *r; ok &= pthread_join(t[i], &r) == 0 && (long)r == i; }
    ok &= counter == 40000;
    printf("%s threads (counter=%ld)\n", ok ? "OK" : "FAIL", counter);
    return ok ? 0 : 1;
}
