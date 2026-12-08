/* aixlibc: pthreads over AIX kernel threads (docs/abi/aixlibc.md § Kernel
 * threads). Public pthread_t = kernel thread id. */
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include "pthread_impl.h"
#include "lock.h"
#include "aix_td.h"
#include "kernel.h"

/* Kernel thread calls: kernel.h's K() pattern (asm labels, no name clash).
 * thread_create/thread_terminate are already imported via libc/unix.imp;
 * thread_setstate is added there (build.sh emits the syscall3264 import). */
#define K(ret, name, args) ret __k_##name args __asm__(#name)
K(long, thread_create, (int, int));
K(int, thread_setstate, (long, void *, void *));
K(void, thread_terminate, (void));
#undef K

#define TD_STACK 262144   /* 256 KiB default (assumed; attr overrides, Task 4) */

hidden void __aix_thread_exit_path(struct aix_td *td);

/* Entry of every worker thread. Kernel-set registers: r1 stack (ours),
 * r2 = libc TOC (set from tramp's own descriptor), r3 = ctl, r13 = td.
 * Must not return. */
static void tramp(struct aix_ctl *c)
{
	unsigned long libctoc;
	__asm__ volatile ("mr %0, 2" : "=r" (libctoc));
	__asm__ volatile ("mr 2, %0" :: "r" ((unsigned long)c->desc[1]));
	c->td->rval = c->run(c->arg);
	__asm__ volatile ("mr 2, %0" :: "r" (libctoc));
	__aix_thread_exit_path(c->td);
}

hidden void __aix_thread_exit_path(struct aix_td *td)
{
	td->state = 1;
	/* Task 1: joiners spin on td->state. Task 3 replaces this with
	 * __aix_futex_wake((int *)&td->state, 1) (and join's spin with
	 * __aix_futex_wait). */
	__k_thread_terminate();
	for (;;) ;
}

unsigned int __aixlibc_pthread_self(void)
{
	return (unsigned int)__aix_current_td()->ktid;
}

int __aixlibc_pthread_equal(unsigned int a, unsigned int b)
{
	return a == b;
}

int __aixlibc_pthread_create(unsigned int *tid, const void *attr,
			     void *(*run)(void *), void *arg)
{
	if (!run) return EINVAL;
	size_t stack = TD_STACK;
	int detach = 0;
	if (attr) {
		/* Task 4 implements attr reading (stacksize, detachstate). */
	}
	__aix_lock_threads();
	struct aix_td *td = __aix_td_alloc();
	if (!td) return EAGAIN;
	td->errno_loc = &td->errno_cell;
	td->join_state = detach;
	td->wake_pipe[0] = td->wake_pipe[1] = -1;
	long ktid = __k_thread_create(0, 0);
	if (ktid < 0) { __aix_td_free(td); return EAGAIN; }
	td->ktid = ktid;
	char *stk = (char *)__k_mmap(0, stack, 3, 0x12, -1, 0);
	/* PROT_READ|PROT_WRITE = 3; AIX flags MAP_PRIVATE(2)|MAP_ANONYMOUS(0x10)
	 * = 0x12 — the row in docs/abi/aixlibc.md confirms it. */
	if (stk == (char *)-1) { __aix_td_free(td); return EAGAIN; }
	td->stack = stk; td->stacklen = stack;
	struct aix_ctl *c = &td->ctl;
	c->run = run; c->arg = arg; c->td = td;
	c->desc = (void **)run;
	unsigned char ts[904] = {0};
	/* The tstate is 904 B (docs/abi/aixlibc.md § Kernel threads): iar at
	 * 264, errnop_addr at 576, and thread_setstate reads all 904. */
	typedef char ts_size_check[(sizeof ts == 904) ? 1 : -1];
	unsigned long *gpr = (unsigned long *)ts;
	gpr[1] = ((unsigned long)stk + stack - 256) & ~15UL;
	void **tdesc = (void **)tramp;
	gpr[2] = (unsigned long)tdesc[1];        /* tramp's TOC (libc) */
	gpr[3] = (unsigned long)c;
	gpr[13] = (unsigned long)td;
	*(unsigned long *)(ts + 264) = (unsigned long)tdesc[0];  /* iar */
	*(int ***)(ts + 576) = &td->errno_loc;   /* kernel stores errno at **this */
	int r = __k_thread_setstate(ktid, (void *)ts, 0);
	if (r) {
		__k_munmap(stk, stack);
		__aix_td_free(td);
		return EINVAL;
	}
	__aix_td_register(td);
	if (tid) *tid = (unsigned int)ktid;
	return 0;
}

int __aixlibc_pthread_join(unsigned int t, void **rval)
{
	struct aix_td *td = __aix_td_find(t);
	if (!td || td->join_state) return EINVAL;
	td->join_state = 1;
	/* Task 1: spin. Task 3 replaces this with
	 * __aix_futex_wait((int *)&td->state, 0, 0). */
	while (!td->state) ;
	if (rval) *rval = td->rval;
	__k_munmap(td->stack, td->stacklen);
	__aix_td_put(td);   /* registered: unlink before freeing */
	return 0;
}

int __aixlibc_pthread_detach(unsigned int t)
{
	struct aix_td *td = __aix_td_find(t);
	if (!td || td->join_state) return EINVAL;
	td->join_state = 1;
	if (td->state) __aix_td_put(td);
	return 0;
}

void __aixlibc_pthread_exit(void *rval)
{
	struct aix_td *td = __aix_current_td();
	td->rval = rval;
	__aix_thread_exit_path(td);
}

/* ---- the td table: one chain of every live descriptor ---- */

static struct aix_td *td_table;

struct aix_td *__aix_current_td(void)
{
	struct aix_td *td = (struct aix_td *)__get_tp();
	/* Pre-start window: r13 may hold garbage (the loader and crt0 do not
	 * set it). Fall back to the main descriptor unless the magic word
	 * matches. Limitation: if r13 holds an unmapped address, reading the
	 * magic word itself faults — theoretical; nothing reaches this before
	 * start() has run. */
	if (!td || td->td_magic != AIX_TD_MAGIC)
		return &__aix_thread0_s;
	return td;
}

void __aix_td_register(struct aix_td *td)
{
	__lock(&__thread_list_lock);
	td->next = td_table;
	td_table = td;
	__unlock(&__thread_list_lock);
}

struct aix_td *__aix_td_find(long ktid)
{
	struct aix_td *td;
	__lock(&__thread_list_lock);
	for (td = td_table; td && td->ktid != ktid; td = td->next) ;
	__unlock(&__thread_list_lock);
	return td;
}

struct aix_td *__aix_td_alloc(void)
{
	struct aix_td *td = calloc(1, sizeof *td);
	if (td)
		td->td_magic = AIX_TD_MAGIC;
	return td;
}

void __aix_td_free(struct aix_td *td)
{
	/* create() error paths only: the td was never registered, so there is
	 * nothing to unlink. A registered td (joined or detached) must go
	 * through __aix_td_put, or the table keeps a dangling node. */
	free(td);
}

void __aix_td_put(struct aix_td *td)
{
	__lock(&__thread_list_lock);
	struct aix_td **pp = &td_table;
	while (*pp && *pp != td)
		pp = &(*pp)->next;
	if (*pp)
		*pp = td->next;
	__unlock(&__thread_list_lock);
	free(td);
}

static int threads_init_done;
void __aix_lock_threads(void)
{
	/* Called by every create before the first td is taken. The test-then-set
	 * is not atomic, but the race is benign: both writers store the same
	 * value, and need_locks only ever goes 0 -> 1 here. */
	if (!threads_init_done) {
		threads_init_done = 1;
		libc.need_locks = 1;   /* musl internals (mallocng, stdio) lock now */
	}
}

/* ---- sync objects on AIX words ----
 *
 * Layouts are measured facts (docs/abi/aixlibc.md § Pthread object layouts;
 * libc/abi/pthread_objects.facts): every object is an array of 64-bit words
 * and its static-initializer flag is one word set to 2 (mutex word[1], once
 * word[5]; spinlock and barrier have no initializer at all). The live state
 * lives in other words, so a statically initialised object is never touched.
 *
 * The live flag is a 4-byte LL/SC word, so it occupies one half of its
 * 64-bit word; which half depends on the machine's endianness. The facts pin
 * only the sizes and the flag words, not where a lock state sits, so the
 * half is ours to choose — every access below uses the same expression, and
 * that is what makes the two ends agree. */
#define MT_LOCK(m) ((volatile int *)((long *)(m) + 2))
#define ON_LOCK(o) ((volatile int *)((long *)(o) + 7))
#define ON_DONE(o) (((long *)(o))[6])
#define SP_LOCK(s) ((volatile int *)(s))

int __aixlibc_pthread_mutex_init(void *m, const void *attr)
{
	long *w = m;
	(void)attr;              /* Task 4 reads the mutex attributes */
	if (w[1] == 2) return 0; /* PTHREAD_MUTEX_INITIALIZER: already ready */
	w[2] = 0;                /* unlocked */
	return 0;
}

int __aixlibc_pthread_mutex_lock(void *m)
{
	while (a_cas(MT_LOCK(m), 0, 1))
		for (int i = 0; i < 64; i++) a_barrier();
	return 0;
}

int __aixlibc_pthread_mutex_unlock(void *m)
{
	a_pre_llsc();
	*MT_LOCK(m) = 0;
	return 0;
}

int __aixlibc_pthread_mutex_trylock(void *m)
{
	return a_cas(MT_LOCK(m), 0, 1) ? EBUSY : 0;
}

int __aixlibc_pthread_mutex_destroy(void *m) { (void)m; return 0; }

int __aixlibc_pthread_once(void *o, void (*fn)(void))
{
	/* Waiters spin here; Task 3 replaces the spin with a futex wait. */
	__lock(ON_LOCK(o));
	if (!ON_DONE(o)) {
		fn();
		ON_DONE(o) = 1;
	}
	__unlock(ON_LOCK(o));
	return 0;
}

int __aixlibc_pthread_spin_init(void *s, int pshared)
{
	(void)pshared;
	*(long *)s = 0;          /* word[0]: unlocked (no static-init flag) */
	return 0;
}

int __aixlibc_pthread_spin_lock(void *s)
{
	while (a_cas(SP_LOCK(s), 0, 1))
		for (int i = 0; i < 64; i++) a_barrier();
	return 0;
}

int __aixlibc_pthread_spin_trylock(void *s)
{
	return a_cas(SP_LOCK(s), 0, 1) ? EBUSY : 0;
}

int __aixlibc_pthread_spin_unlock(void *s)
{
	a_pre_llsc();
	*SP_LOCK(s) = 0;
	return 0;
}

int __aixlibc_pthread_spin_destroy(void *s) { (void)s; return 0; }
