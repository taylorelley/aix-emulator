/* r13 is the AIX 64-bit thread pointer (reserved register). Verify it
 * survives (a) ordinary function calls at -O2 and (b) a kernel call. */
#include <stdio.h>
#include <stdlib.h>
long thread_create(int, int);
int thread_setstate(long, void *, void *);
void thread_terminate(void);
static volatile long got;
static int dummy_err;
static int *errcell = &dummy_err;
static long deep(long x) { volatile long s = 0; for (int i = 0; i < 50; i++) s += x * i; return s; }
/* r13 as seen after a nested call. (The plan's first draft returned
 * deep(v)+v here, which never equals v for a nonzero r13; the comparison
 * below tests r13, so mid() must hand back the register, not arithmetic.) */
static long mid(void) { unsigned long v; __asm__ volatile ("mr %0,13":"=r"(v)); long s = deep((long)v); (void)s; __asm__ volatile ("mr %0,13":"=r"(v)); return (long)v; }
static void worker(void *arg) {
	unsigned long v;
	__asm__ volatile ("mr %0,13":"=r"(v));
	long a = mid();          /* r13 after calls */
	int kclose(int) __asm__("close");
	kclose(-1);              /* r13 after a kernel call */
	unsigned long b;
	__asm__ volatile ("mr %0,13":"=r"(b));
	/* 1: the kernel installed tstate gpr13 and it stayed put across the
	 * calls; 2: clobbered or never installed. */
	got = (v == 0x12340000 && a == (long)v && b == v) ? 1 : 2;
	thread_terminate();
	(void)arg;
}
int main(void) {
	setvbuf(stdout, 0, _IONBF, 0);
	unsigned long v;
	__asm__ volatile ("mr %0,13":"=r"(v));
	long c = mid();
	printf("main: set=%#lx after-calls=%#lx %s\n", v, c, c == (long)v ? "STABLE" : "CLOBBERED");
	long tid = thread_create(0, 0);
	unsigned char *ts = calloc(1, 904);
	unsigned long *g = (unsigned long *)ts;
	char *stk = malloc(1 << 16);
	void **d = (void **)worker;
	g[1] = ((unsigned long)stk + (1 << 16) - 256) & ~15UL;
	g[2] = (unsigned long)d[1]; g[3] = 0; g[13] = 0x12340000;
	*(unsigned long *)(ts + 264) = (unsigned long)d[0];
	/* The AIX kernel stores a thread's errno at **errnop_addr (tstate+576)
	 * unconditionally: with the field NULL, kclose(-1)'s errno write faults
	 * (observed as SIGSEGV on the AIX 7.2 VM). aixemu tolerates NULL. */
	*(int ***)(ts + 576) = &errcell;
	if (tid < 0 || thread_setstate(tid, ts, 0)) {
		printf("FAIL r13: thread start failed (tid=%ld)\n", tid);
		return 1;   /* no worker will ever set got */
	}
	while (!got) ;
	printf("worker: %s\n", got == 1 ? "OK" : "FAIL");
	int ok = got == 1 && c == (long)v;   /* worker and main both stable */
	printf("%s\n", ok ? "OK r13 stable" : "FAIL r13 clobbered");
	return ok ? 0 : 1;
}
