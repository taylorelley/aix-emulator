/* aixlibc: the thread-related hooks musl's code paths need. Threads come
 * from AIX kernel threads (docs/abi/aixlibc.md § Kernel threads); libc's own
 * locks are real LL/SC spinlocks, taken from the first thread create on
 * (libc.need_locks, set by __aix_lock_threads). */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include "pthread_impl.h"
#include "syscall.h"
#include "aix_td.h"

long (__syscall_cp)(syscall_arg_t n, syscall_arg_t a, syscall_arg_t b, syscall_arg_t c,
		  syscall_arg_t d, syscall_arg_t e, syscall_arg_t f)
{
	return __aix_syscall(n, a, b, c, d, e, f);
}

int pthread_setcancelstate(int new, int *old)
{
	if (old)
		*old = 0;
	return 0;
}

int pthread_sigmask(int how, const sigset_t *restrict set, sigset_t *restrict old)
{
	int r = -__syscall(SYS_rt_sigprocmask, how, set, old, _NSIG / 8);
	return r;
}

void __synccall(void (*func)(void *), void *ctx)
{
	func(ctx);
}

int __clone(int (*func)(void *), void *stack, int flags, void *arg, ...)
{
	/* musl's __clone hook: start a kernel thread running func on the
	 * caller-provided stack. v1 assumes the stack is a TD_STACK-sized region
	 * based at `stack` (musl passes no size, and nothing in this build calls
	 * __clone yet -- this completes the hook set). flags and the variadic
	 * tail are unused on AIX. The cloned function must not return. */
	(void)flags;
	return (int)__aix_kernel_thread_run((void **)func, arg, stack, TD_STACK);
}

int __lsysinfo(void *info)
{
	return -ENOSYS;
}

/* Locks: LL/SC spinlocks (primitives in libc/arch/aix/atomic_arch.h; musl's
 * a_cas is the lwarx/stwcx pair, which a bare stwcx is not — with no
 * reservation held it always fails, measured under aixemu). Held only for
 * short critical sections (td table, waiter table, mallocng internals).
 * libc.need_locks is set when the first thread is created, so musl internals
 * take these locks from then on. */
volatile int __thread_list_lock;
void __lock(volatile int *l)
{
	while (a_cas(l, 0, 1))
		for (int i = 0; i < 64; i++) a_barrier();
}

void __unlock(volatile int *l)
{
	a_pre_llsc();          /* sync: this thread's stores precede the release */
	*l = 0;
}
void __inhibit_ptc(void) {}
void __release_ptc(void) {}
void pthread_testcancel(void) {}

/* AIX's h_errno is *h_errno_which() (netdb.h). */
void *h_errno_which(void)
{
	return &__pthread_self()->h_errno_val;
}
