/* aixlibc: the thread-related hooks musl's single-threaded code paths need.
 * Threads come from AIX's libpthreads; inside libc the process is treated as
 * single-threaded for now. */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include "pthread_impl.h"
#include "syscall.h"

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
	return -ENOSYS;
}

int __lsysinfo(void *info)
{
	return -ENOSYS;
}

/* Locks: libc runs single-threaded inside (libc.need_locks stays 0). */
volatile int __thread_list_lock;
void __lock(volatile int *l) {}
void __unlock(volatile int *l) {}
void __inhibit_ptc(void) {}
void __release_ptc(void) {}
void pthread_testcancel(void) {}

/* AIX's h_errno is *h_errno_which() (netdb.h). */
void *h_errno_which(void)
{
	return &__pthread_self()->h_errno_val;
}
