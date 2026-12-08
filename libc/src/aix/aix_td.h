/* aixlibc: private thread-descriptor interface (start.c, pthread.c, futex.c). */
#ifndef AIXLIBC_AIX_TD_H
#define AIXLIBC_AIX_TD_H
#include <pthread.h>
#include <time.h>
#include "pthread_impl.h"

/* Trampoline control block: lives inside the td (embedded, not pointed at);
 * r3 at thread start. desc is the function descriptor of run: [0] code,
 * [1] TOC. */
struct aix_ctl {
	void *(*run)(void *);
	void *arg;
	void **desc;
	struct aix_td *td;
};

/* Magic word validating a candidate thread pointer (r13) in
 * __aix_current_td(). The plan suggested 0xA1XD7D0; that is not valid hex,
 * so the 'X' is dropped. Set in __aix_td_alloc() and for the main td in
 * start(). */
#define AIX_TD_MAGIC 0xA1D7D0

/* One descriptor per thread. The first member is musl's struct pthread so
 * __get_tp() (r13) casts straight to it; everything else is ours. Public
 * pthread_t = the kernel thread id (ktid). */
struct aix_td {
	struct pthread td;      /* musl descriptor; offset 0 = thread pointer */
	long td_magic;          /* AIX_TD_MAGIC once initialised */
	int *errno_loc;         /* this thread's errno cell (main: the /unix errno) */
	int errno_cell;         /* worker threads' errno storage */
	long ktid;              /* kernel thread id = public pthread_t */
	void *rval;             /* pthread_exit value / start()'s return */
	volatile int state;     /* 0 running, 1 finished (join waits on it) */
	int join_state;         /* 0 joinable, 1 already joined or detached */
	int wake_pipe[2];       /* futex wake pipe, created lazily (Task 3) */
	char *stack;            /* thread stack base (join frees it) */
	size_t stacklen;
	struct aix_ctl ctl;     /* trampoline control block (Task 1) */
	struct aix_td *next;    /* td table chain */
};

struct aix_td *__aix_current_td(void);   /* r13, with pre-start fallback */
extern struct aix_td __aix_thread0_s __asm__("__aix_thread0");  /* start.c */
struct aix_td *__aix_td_find(long ktid);
void __aix_td_register(struct aix_td *);
struct aix_td *__aix_td_alloc(void);
void __aix_td_free(struct aix_td *);
void __aix_td_put(struct aix_td *);      /* free a finished non-joinable td */
void __aix_lock_threads(void);           /* first-create hook (Task 2) */
long __aix_futex_wait(int *addr, int val, const struct timespec *ts);  /* Task 3 */
long __aix_futex_wake(int *addr, int n);                                /* Task 3 */
#endif
