/* Task 5 (libpthreads): thread-directed signal delivery under aixemu.
 *
 * Thread A installs a SIGUSR1 handler and blocks SIGUSR1; thread B waits
 * until A is blocked, then thread_kills A (the kernel call that delivers to
 * one thread). A unblocks, the pending signal is delivered to A alone, and
 * the handler records _thread_self() -- main checks the id is A's, which
 * proves the delivery was thread-directed: the handler table is per-process,
 * so a signal landing on any other thread would run the same handler there
 * (recorded id wrong) or kill a thread that never installed one.
 *
 * AIX interface facts (docs/abi/aixemu.md, docs/abi/aixlibc.md):
 *  - _sigaction(sig, act, oact): struct sigaction 48 bytes -- handler @0,
 *    sa_mask @8 (4 words, 0 = block nothing extra), int sa_flags @40.
 *  - sigprocmask(how, set, oset): 64-bit sigset, signal s is bit s-1 of
 *    word 0; SIGUSR1 30, SIG_BLOCK 0, SIG_SETMASK 2 (macros.facts).
 *  - thread_create/thread_setstate/thread_terminate/thread_kill and
 *    _thread_self are kernel calls; thread_kill(tid, sig) signals the one
 *    thread tid (aixemu: tgkill to the thread's Linux tid).
 *
 * Build and run. The kernel imports follow the kthread.imp pattern; this
 * probe needs thread_kill/_sigaction/sigprocmask, which kthread.imp does
 * not list, so the import file is generated here (a follow-up may extend
 * kthread.imp or commit this file as kthread-sig.imp):
 *   printf '#! /unix\nthread_create syscall3264\nthread_setstate syscall3264\nthread_terminate syscall3264\nthread_kill syscall3264\n_thread_self syscall3264\n_sigaction syscall3264\nsigprocmask syscall3264\n' > /tmp/kthread-sig.imp
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/kthread-sig.c \
 *       -Wl,-bI:/tmp/kthread-sig.imp -o /tmp/ksig
 *   AIXEMU_LIB=build/libc timeout 60 aixemu/aixemu /tmp/ksig
 * Expected: "OK ..." and exit 0. */
#include <stdio.h>
#include <stdlib.h>

long thread_create(int, int);
int thread_setstate(long, void *, void *);
void thread_terminate(void);
long thread_kill(long, long);
long _thread_self(void);
int _sigaction(int, void *, void *);
int sigprocmask(int, void *, void *);

#define SIGUSR1 30
#define SIG_BLOCK 0
#define SIG_SETMASK 2

struct aix_sigaction { unsigned long handler, mask[4]; int flags, pad; };

static volatile long handler_tid;   /* _thread_self() inside the handler */
static volatile int handler_ran;    /* 1 = ran; negative = a setup call failed */
static volatile int a_blocked;      /* A has the handler installed and SIGUSR1 blocked */
static volatile long kill_rc;       /* thread_kill's return, from B */
static long a_tid;

static void usr1(int sig, void *info, void *ctx)
{
	(void)sig; (void)info; (void)ctx;
	handler_tid = _thread_self();   /* must be A's id */
	handler_ran = 1;
}

static void worker_a(void)
{
	unsigned long block[4] = {1UL << (SIGUSR1 - 1), 0, 0, 0};
	unsigned long empty[4] = {0, 0, 0, 0};
	struct aix_sigaction act;
	act.handler = (unsigned long)usr1;
	for (int i = 0; i < 4; i++)
		act.mask[i] = 0;
	act.flags = 0;
	act.pad = 0;
	if (_sigaction(SIGUSR1, &act, 0)) { handler_ran = -1; thread_terminate(); }
	if (sigprocmask(SIG_BLOCK, block, 0)) { handler_ran = -2; thread_terminate(); }
	a_blocked = 1;
	/* B kills while we are blocked; unblock and the pending SIGUSR1 runs
	 * the handler on this thread (sigprocmask delivers pending unblocked
	 * signals before returning). */
	if (sigprocmask(SIG_SETMASK, empty, 0)) { handler_ran = -3; thread_terminate(); }
	for (long i = 0; i < 200000000 && !handler_ran; i++)
		;
	thread_terminate();
}

static void worker_b(void)
{
	for (long i = 0; i < 200000000 && !a_blocked; i++)
		;
	kill_rc = a_blocked ? thread_kill(a_tid, SIGUSR1) : -999;
	thread_terminate();
}

/* Start one kernel thread running fn; returns its id, or 0 on a
 * thread_setstate failure. The tstate pattern is tests/aixemu/progs/
 * kthread.c's (docs/abi/aixlibc.md § Kernel threads). */
static long start(void (*fn)(void))
{
	long tid = thread_create(0, 0);
	unsigned char *ts = calloc(1, 904);
	unsigned long *gpr = (unsigned long *)ts;
	char *stk = malloc(1 << 16);
	void **desc = (void **)fn;
	unsigned long toc;
	__asm__("mr %0,2" : "=r"(toc));
	gpr[1] = ((unsigned long)stk + (1 << 16) - 256) & ~15UL;
	gpr[2] = (unsigned long)desc[1];
	gpr[3] = 0;
	*(unsigned long *)(ts + 264) = (unsigned long)desc[0];  /* iar */
	if (thread_setstate(tid, (void *)ts, 0))
		return 0;
	return tid;
}

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);
	a_tid = start(worker_a);
	long b_tid = start(worker_b);
	if (!a_tid || !b_tid) {
		printf("FAIL thread_setstate (a=%ld b=%ld)\n", a_tid, b_tid);
		return 1;
	}
	for (long i = 0; i < 400000000 && !handler_ran; i++)
		;
	int ok = handler_ran == 1 && handler_tid == a_tid && kill_rc == 0;
	printf("%s thread_kill(%ld, SIGUSR1): handler_ran=%d on tid %ld (want %ld), kill rc %ld\n",
	       ok ? "OK" : "FAIL", a_tid, handler_ran, handler_tid, a_tid, kill_rc);
	return ok ? 0 : 1;
}