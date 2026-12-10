/* Task 5 (libpthreads): exit while other kernel threads run (aixemu).
 *
 * Main creates 4 kernel threads that spin on a flag nobody sets, waits
 * until all 4 are spinning, then calls exit(3). The process must terminate
 * with status 3 -- no hang and no crash: the exit path must end every
 * thread (Linux exit_group, reached through the kernel's _exit call), not
 * just the calling one (a per-thread exit would leave the 4 spinners alive
 * and the process would never terminate).
 *
 * The tstate/kernel-thread pattern is tests/aixemu/progs/kthread.c's
 * (docs/abi/aixlibc.md § Kernel threads).
 *
 * Build and run (every kernel call this probe uses is in kthread.imp):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/kthread-exit.c \
 *       -Wl,-bI:tests/aixemu/progs/kthread.imp -o /tmp/kexit
 *   AIXEMU_LIB=build/libc timeout 60 aixemu/aixemu /tmp/kexit; echo $?
 * Expected: "4 threads spinning; exit(3)" on stdout and exit status 3. */
#include <stdio.h>
#include <stdlib.h>

long thread_create(int, int);
int thread_setstate(long, void *, void *);
void thread_terminate(void);

static volatile int flag;             /* never set: the threads spin */
static volatile int started[4];       /* one per thread, no update race */

static void spin(void *arg)
{
	started[(long)arg] = 1;
	while (!flag)
		;
	thread_terminate();
}

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);
	for (int i = 0; i < 4; i++) {
		long tid = thread_create(0, 0);
		unsigned char *ts = calloc(1, 904);
		unsigned long *gpr = (unsigned long *)ts;
		char *stk = malloc(1 << 16);
		void **desc = (void **)spin;
		unsigned long toc;
		__asm__("mr %0,2" : "=r"(toc));
		gpr[1] = ((unsigned long)stk + (1 << 16) - 256) & ~15UL;
		gpr[2] = (unsigned long)desc[1];
		gpr[3] = (unsigned long)(long)i;
		*(unsigned long *)(ts + 264) = (unsigned long)desc[0];  /* iar */
		if (thread_setstate(tid, (void *)ts, 0)) {
			printf("FAIL thread_setstate %d\n", i);
			return 1;
		}
	}
	for (long i = 0; i < 400000000; i++) {
		int n = 0;
		for (int j = 0; j < 4; j++)
			n += started[j];
		if (n == 4)
			break;
	}
	for (int j = 0; j < 4; j++)
		if (!started[j]) {
			printf("FAIL thread %d never started\n", j);
			return 1;
		}
	printf("4 threads spinning; exit(3)\n");
	exit(3);
}
