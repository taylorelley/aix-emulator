/* libpthreads: td-table regression — reverse-order joins plus chunk reuse.
 *
 * Creates four threads, joins them in reverse creation order (3, 2, 1, 0),
 * and creates one more thread between the first join and the rest: the join
 * frees the joined thread's descriptor, so that create reuses the very same
 * chunk. With a use-after-free in join (freeing a registered td without
 * unlinking it from the table), the reused node's ->next points at itself
 * and the next table walk spins forever — timeout = FAIL. After the fix
 * (join unlinks before freeing) the chain stays clean and every join
 * returns the right rval.
 *
 * Each worker also verifies per-thread errno end to end: close(-1) must set
 * the worker's own errno to EBADF (9) — the kernel reaches that cell through
 * errnop_addr at tstate+576 (docs/abi/aixlibc.md § Kernel threads).
 *
 * Build and run (private __aixlibc_pthread_* symbols; link the archive
 * directly, as for the Task-1 gate probe):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/pthread-join-order.c \
 *       -o /tmp/jo build/libc/libc.a
 *   AIXEMU_LIB=build/libc timeout 30 aixemu/aixemu /tmp/jo
 */
typedef unsigned int pthread_t;
int __aixlibc_pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
int __aixlibc_pthread_join(pthread_t, void **);
extern int printf(const char *, ...);
extern int *_Errno(void);
static long counter;
static volatile int errno_ok = 1;
static void *work(void *arg) {
	int close(int) __asm__("close");
	close(-1);                         /* kernel: errno = EBADF (9) */
	if (*_Errno() != 9) errno_ok = 0;  /* the worker's own errno cell */
	__atomic_fetch_add(&counter, (long)arg, __ATOMIC_SEQ_CST);   /* workers overlap */
	return (void *)(long)arg;
}
int main(void) {
	pthread_t t[5]; int ok = 1;
	for (long i = 0; i < 4; i++) ok &= __aixlibc_pthread_create(&t[i], 0, work, (void *)i) == 0;
	void *r;
	ok &= __aixlibc_pthread_join(t[3], &r) == 0 && (long)r == 3;  /* reverse order starts */
	ok &= __aixlibc_pthread_create(&t[4], 0, work, (void *)4) == 0; /* reuses td3's chunk */
	for (int i = 2; i >= 0; i--) ok &= __aixlibc_pthread_join(t[i], &r) == 0 && (long)r == i;
	ok &= __aixlibc_pthread_join(t[4], &r) == 0 && (long)r == 4;
	ok &= counter == 10 && errno_ok;
	printf("%s join-order (counter=%ld errno_ok=%d)\n", ok ? "OK" : "FAIL", counter, errno_ok);
	return ok ? 0 : 1;
}
