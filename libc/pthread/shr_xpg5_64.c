/* aixlibc: libpthreads.a(shr_xpg5_64.o), AIX's pthread library, as a thin
 * re-export of aixlibc's private __aixlibc_pthread_* symbols (the libiconv
 * pattern). Public types by hand: pthread_t is unsigned int, attr is void *.
 * v1 implements the core API; the rest of AIX's export list is not provided
 * (docs/abi/aixlibc.md). */
#include <stddef.h>
typedef unsigned int pthread_t;
typedef void *pthread_attr_t;
struct timespec { long tv_sec; long tv_nsec; };
typedef struct { unsigned long __bits[4]; } sigset_t;

/* Imported from libc.a(shr_64.o) via -bI (one declaration per implemented
 * function; signatures match libc's private exports): */
int  __aixlibc_pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
int  __aixlibc_pthread_join(pthread_t, void **);
int  __aixlibc_pthread_detach(pthread_t);
pthread_t __aixlibc_pthread_self(void);
int  __aixlibc_pthread_equal(pthread_t, pthread_t);
void __aixlibc_pthread_exit(void *);
int  __aixlibc_pthread_setcancelstate(int, int *);
void __aixlibc_pthread_testcancel(void);
int  __aixlibc_pthread_sigmask(int, const void *, void *);
int  __aixlibc_pthread_mutex_init(void *, const void *);
int  __aixlibc_pthread_mutex_lock(void *);
int  __aixlibc_pthread_mutex_unlock(void *);
int  __aixlibc_pthread_mutex_trylock(void *);
int  __aixlibc_pthread_mutex_destroy(void *);
int  __aixlibc_pthread_once(void *, void (*)(void));
int  __aixlibc_pthread_cond_init(void *, const void *);
int  __aixlibc_pthread_cond_destroy(void *);
int  __aixlibc_pthread_cond_signal(void *);
int  __aixlibc_pthread_cond_broadcast(void *);
int  __aixlibc_pthread_cond_wait(void *, void *);
int  __aixlibc_pthread_cond_timedwait(void *, void *, const struct timespec *);
int  __aixlibc_pthread_rwlock_init(void *, const void *);
int  __aixlibc_pthread_rwlock_destroy(void *);
int  __aixlibc_pthread_rwlock_rdlock(void *);
int  __aixlibc_pthread_rwlock_wrlock(void *);
int  __aixlibc_pthread_rwlock_tryrdlock(void *);
int  __aixlibc_pthread_rwlock_trywrlock(void *);
int  __aixlibc_pthread_rwlock_unlock(void *);
int  __aixlibc_pthread_barrier_init(void *, const void *, unsigned int);
int  __aixlibc_pthread_barrier_destroy(void *);
int  __aixlibc_pthread_barrier_wait(void *);
int  __aixlibc_pthread_spin_init(void *, int);
int  __aixlibc_pthread_spin_lock(void *);
int  __aixlibc_pthread_spin_trylock(void *);
int  __aixlibc_pthread_spin_unlock(void *);
int  __aixlibc_pthread_spin_destroy(void *);
int  __aixlibc_pthread_attr_init(void *);
int  __aixlibc_pthread_attr_destroy(void *);
int  __aixlibc_pthread_attr_setstacksize(void *, size_t);
int  __aixlibc_pthread_attr_getstacksize(const void *, size_t *);
int  __aixlibc_pthread_attr_setdetachstate(void *, int);
int  __aixlibc_pthread_attr_getdetachstate(const void *, int *);

int pthread_create(pthread_t *t, const pthread_attr_t *a, void *(*r)(void *), void *arg)
{ return __aixlibc_pthread_create(t, a, r, arg); }
int pthread_join(pthread_t t, void **r) { return __aixlibc_pthread_join(t, r); }
int pthread_detach(pthread_t t) { return __aixlibc_pthread_detach(t); }
pthread_t pthread_self(void) { return __aixlibc_pthread_self(); }
int pthread_equal(pthread_t a, pthread_t b) { return __aixlibc_pthread_equal(a, b); }
void pthread_exit(void *r) { __aixlibc_pthread_exit(r); }
int pthread_setcancelstate(int state, int *old) { return __aixlibc_pthread_setcancelstate(state, old); }
void pthread_testcancel(void) { __aixlibc_pthread_testcancel(); }
int pthread_sigmask(int how, const sigset_t *set, sigset_t *old)
{ return __aixlibc_pthread_sigmask(how, set, old); }
int pthread_mutex_init(void *m, const void *a) { return __aixlibc_pthread_mutex_init(m, a); }
int pthread_mutex_lock(void *m) { return __aixlibc_pthread_mutex_lock(m); }
int pthread_mutex_unlock(void *m) { return __aixlibc_pthread_mutex_unlock(m); }
int pthread_mutex_trylock(void *m) { return __aixlibc_pthread_mutex_trylock(m); }
int pthread_mutex_destroy(void *m) { return __aixlibc_pthread_mutex_destroy(m); }
int pthread_once(void *o, void (*fn)(void)) { return __aixlibc_pthread_once(o, fn); }
int pthread_cond_init(void *c, const void *a) { return __aixlibc_pthread_cond_init(c, a); }
int pthread_cond_destroy(void *c) { return __aixlibc_pthread_cond_destroy(c); }
int pthread_cond_signal(void *c) { return __aixlibc_pthread_cond_signal(c); }
int pthread_cond_broadcast(void *c) { return __aixlibc_pthread_cond_broadcast(c); }
int pthread_cond_wait(void *c, void *m) { return __aixlibc_pthread_cond_wait(c, m); }
int pthread_cond_timedwait(void *c, void *m, const struct timespec *ts)
{ return __aixlibc_pthread_cond_timedwait(c, m, ts); }
int pthread_rwlock_init(void *r, const void *a) { return __aixlibc_pthread_rwlock_init(r, a); }
int pthread_rwlock_destroy(void *r) { return __aixlibc_pthread_rwlock_destroy(r); }
int pthread_rwlock_rdlock(void *r) { return __aixlibc_pthread_rwlock_rdlock(r); }
int pthread_rwlock_wrlock(void *r) { return __aixlibc_pthread_rwlock_wrlock(r); }
int pthread_rwlock_tryrdlock(void *r) { return __aixlibc_pthread_rwlock_tryrdlock(r); }
int pthread_rwlock_trywrlock(void *r) { return __aixlibc_pthread_rwlock_trywrlock(r); }
int pthread_rwlock_unlock(void *r) { return __aixlibc_pthread_rwlock_unlock(r); }
int pthread_barrier_init(void *b, const void *a, unsigned int n)
{ return __aixlibc_pthread_barrier_init(b, a, n); }
int pthread_barrier_destroy(void *b) { return __aixlibc_pthread_barrier_destroy(b); }
int pthread_barrier_wait(void *b) { return __aixlibc_pthread_barrier_wait(b); }
int pthread_spin_init(void *s, int p) { return __aixlibc_pthread_spin_init(s, p); }
int pthread_spin_lock(void *s) { return __aixlibc_pthread_spin_lock(s); }
int pthread_spin_trylock(void *s) { return __aixlibc_pthread_spin_trylock(s); }
int pthread_spin_unlock(void *s) { return __aixlibc_pthread_spin_unlock(s); }
int pthread_spin_destroy(void *s) { return __aixlibc_pthread_spin_destroy(s); }
int pthread_attr_init(pthread_attr_t *a) { return __aixlibc_pthread_attr_init(a); }
int pthread_attr_destroy(pthread_attr_t *a) { return __aixlibc_pthread_attr_destroy(a); }
int pthread_attr_setstacksize(pthread_attr_t *a, size_t s)
{ return __aixlibc_pthread_attr_setstacksize(a, s); }
int pthread_attr_getstacksize(const pthread_attr_t *a, size_t *s)
{ return __aixlibc_pthread_attr_getstacksize(a, s); }
int pthread_attr_setdetachstate(pthread_attr_t *a, int d)
{ return __aixlibc_pthread_attr_setdetachstate(a, d); }
int pthread_attr_getdetachstate(const pthread_attr_t *a, int *d)
{ return __aixlibc_pthread_attr_getdetachstate(a, d); }

/* crt0 hook chain (docs/abi/crt0-64.md): libpthreads init_64.o calls this
 * via __pth_init_routine. v1 records nothing — all state is set up lazily
 * at first pthread_create. VERIFIED on the AIX VM (2026-12-09, probes
 * kpth-fire + pth-hooks): the loader/crt0 fires __pth_init_routine at
 * startup, unconditionally, with arguments observed; our __pth_init
 * resolves and is called. IBM-internal __pth_init semantics remain unknown
 * and unnecessary for v1 (empty body is fine). */
void __pth_init(long ctx, long n_pthreads, int c, void *pd)
{ (void)ctx; (void)n_pthreads; (void)c; (void)pd; }

/* __pthread: the data blob init_64.o passes to __pth_init. Size/contents
 * not established on AIX (VM checklist); a zeroed blob is a safe
 * placeholder. */
long __pthread[16];
