/* aixlibc: pthreads over AIX kernel threads (docs/abi/aixlibc.md § Kernel
 * threads). Public pthread_t = kernel thread id. */
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "pthread_impl.h"
#include "lock.h"
#include "aix_td.h"
#include "kernel.h"

/* Kernel thread calls: kernel.h's K() pattern (asm labels, no name clash).
 * thread_create/thread_terminate are already imported via libc/unix.imp;
 * thread_setstate is added there (build.sh emits the syscall3264 import). */
#define K(ret, name, args) ret __k_##name args __asm__(#name)
K(long, thread_create, (int, int));
K(long, thread_kill, (long, long));
K(int, thread_setstate, (long, void *, void *));
K(void, thread_terminate, (void));
#undef K

hidden void __aix_thread_exit_path(struct aix_td *td);
static void td_reclaim_detached(struct aix_td *td);
static void td_put_locked(struct aix_td *td);
static struct aix_td *td_table;   /* every live descriptor; __thread_list_lock */

/* The attr object (docs/abi/aixlibc.md § libpthreads.a(shr_xpg5_64.o)): ours,
 * behind the public pthread_attr_t handle (void *). The public attr entry
 * points take pthread_attr_t * -- a slot holding the handle (AIX 7.2 usage:
 * pthread_attr_init(&attr); pthread_create(&t, &attr, ...)). */
struct aix_pthread_attr {
	long stacksize;
	long detachstate;   /* 0 PTHREAD_CREATE_JOINABLE, 1 PTHREAD_CREATE_DETACHED */
};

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
	a_barrier();               /* publish state before the wake unlinks it */
	/* Joiners futex-wait on td->state (Task 3 replaced the spin). */
	__aix_futex_wake((int *)&td->state, 1);
	/* A detached thread recycles itself here (join_state==2); a joinable one
	 * is recycled by its joiner. td_reclaim_detached makes the two mutually
	 * exclusive, so a td is never put twice. */
	td_reclaim_detached(td);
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
	int detach = 0;   /* join_state: 0 joinable, 2 detached */
	if (attr) {
		/* attr is the public slot (const pthread_attr_t *, pthread_attr_t
		 * = void *): one dereference to our object. */
		struct aix_pthread_attr *a = *(struct aix_pthread_attr *const *)attr;
		if (!a) return EINVAL;
		if (a->stacksize > 0) stack = (size_t)a->stacksize;
		if (a->detachstate == 1) detach = 2;   /* PTHREAD_CREATE_DETACHED */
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
	td->td.tid = (int)ktid;
	char *stk = (char *)__k_mmap(0, stack, 3, 0x12, -1, 0);
	/* PROT_READ|PROT_WRITE = 3; AIX flags MAP_PRIVATE(2)|MAP_ANONYMOUS(0x10)
	 * = 0x12 — the row in docs/abi/aixlibc.md confirms it. */
	if (stk == (char *)-1) {
		td->ktid = 0;   /* the kernel thread never started: not pollable */
		__aix_td_free(td);
		return EAGAIN;
	}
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
	/* Register before the thread can run: on aixemu setstate starts it at
	 * once, and a detached worker that finishes before the creator gets
	 * here puts its td on the freelist -- registering after that would
	 * leave the same td both free and live. A failed start unregisters it
	 * again through __aix_td_free (the put unlinks it). */
	__aix_td_register(td);
	int r = __k_thread_setstate(ktid, (void *)ts, 0);
	if (r) {
		/* Do not munmap here. The td goes through __aix_td_free -> put onto
		 * the freelist with the stack still attached, and __aix_td_alloc
		 * releases it on reuse -- the same deferred-munmap design join and
		 * detach use. (setstate failed, so no thread ever started on this
		 * stack; there is no unwind to race.) Munmapping here while leaving
		 * td->stack set would make put/reuse munmap it a second time. */
		td->ktid = 0;   /* the kernel thread never started: not pollable */
		__aix_td_free(td);
		return EINVAL;
	}
	if (tid) *tid = (unsigned int)ktid;
	return 0;
}

int __aixlibc_pthread_join(unsigned int t, void **rval)
{
	/* Claim under the table lock: a td still in the table has not been
	 * put, so it cannot be recycled between the lookup and the claim. */
	struct aix_td *td;
	__lock(&__thread_list_lock);
	for (td = td_table; td && td->ktid != t; td = td->next) ;
	if (td && a_cas(&td->join_state, 0, 1)) td = 0;
	__unlock(&__thread_list_lock);
	if (!td) return EINVAL;
	/* Task 3: futex-wait on td->state instead of spinning. The exiting thread
	 * sets state=1 (with a barrier) and wakes it. */
	while (!td->state)
		__aix_futex_wait((int *)&td->state, 0, 0);
	if (rval) *rval = td->rval;
	/* The stack is not unmapped here: the exiting thread may still be running
	 * on it (thread_terminate). It is released when the recycled td is reused
	 * (__aix_td_alloc), by which point the thread is long gone. */
	__aix_td_put(td);   /* registered: unlink, close pipes, recycle */
	return 0;
}

int __aixlibc_pthread_detach(unsigned int t)
{
	/* If the thread has already finished its exit path saw join_state!=2 and
	 * did not reclaim, so reclaim it here; otherwise the exit path reclaims
	 * itself (the 2->3 claim makes the two mutually exclusive). Lookup,
	 * claim and reclaim all run under the table lock: the td cannot be put
	 * and recycled for another thread between them, so a stale claim can
	 * never land on a replacement's join_state. */
	struct aix_td *td;
	int r = EINVAL;
	__lock(&__thread_list_lock);
	for (td = td_table; td && td->ktid != t; td = td->next) ;
	if (td && !a_cas(&td->join_state, 0, 2)) {
		r = 0;
		if (td->state && a_cas(&td->join_state, 2, 3) == 2)
			td_put_locked(td);
	}
	__unlock(&__thread_list_lock);
	return r;
}

void __aixlibc_pthread_exit(void *rval)
{
	struct aix_td *td = __aix_current_td();
	td->rval = rval;
	__aix_thread_exit_path(td);
}

/* ---- pthread_attr_t: our object behind the public void * handle ----
 *
 * Public ABI (docs/abi/aixlibc.md § Pthread object layouts): pthread_attr_t
 * is void *, and every attr entry point takes pthread_attr_t * -- a slot
 * holding the handle. PTHREAD_STACK_MIN is 16384
 * (sysroot/abi/macros.facts); the default stack size is TD_STACK (assumed;
 * VM checklist). */
int __aixlibc_pthread_attr_init(void *attr)
{
	struct aix_pthread_attr **slot = attr;
	if (!slot) return EINVAL;
	struct aix_pthread_attr *a = calloc(1, sizeof *a);
	if (!a) return ENOMEM;
	a->stacksize = TD_STACK;
	*slot = a;
	return 0;
}

int __aixlibc_pthread_attr_destroy(void *attr)
{
	struct aix_pthread_attr **slot = attr;
	if (!slot || !*slot) return EINVAL;
	free(*slot);
	*slot = 0;
	return 0;
}

int __aixlibc_pthread_attr_setstacksize(void *attr, size_t size)
{
	struct aix_pthread_attr **slot = attr;
	if (!slot || !*slot) return EINVAL;
	if (size < 16384) return EINVAL;   /* PTHREAD_STACK_MIN (macros.facts) */
	if (size > (size_t)LONG_MAX) return EINVAL;   /* create could not honour it */
	(*slot)->stacksize = (long)size;
	return 0;
}

int __aixlibc_pthread_attr_getstacksize(const void *attr, size_t *size)
{
	struct aix_pthread_attr *const *slot = attr;
	if (!slot || !*slot || !size) return EINVAL;
	*size = (size_t)(*slot)->stacksize;
	return 0;
}

int __aixlibc_pthread_attr_setdetachstate(void *attr, int state)
{
	struct aix_pthread_attr **slot = attr;
	if (!slot || !*slot) return EINVAL;
	if (state != 0 && state != 1) return EINVAL;   /* JOINABLE / DETACHED */
	(*slot)->detachstate = state;
	return 0;
}

int __aixlibc_pthread_attr_getdetachstate(const void *attr, int *state)
{
	struct aix_pthread_attr *const *slot = attr;
	if (!slot || !*slot || !state) return EINVAL;
	*state = (int)(*slot)->detachstate;
	return 0;
}

/* ---- cancel state and signal mask (v1 minimal) ----
 *
 * v1 has no cancellation: there is no pthread_cancel and no cancellation
 * point, so the cancel state is inert -- setcancelstate reports the constant
 * previous state (PTHREAD_CANCEL_ENABLE) and testcancel never fires.
 * pthread_sigmask forwards to the kernel's sigprocmask: every pthread is a
 * kernel thread with its own mask, so the kernel call acts on the caller's
 * mask (the tstate sigmask field is the kernel's own copy of it). Returns 0
 * or the positive error number, as AIX's pthread functions do. */
int __aixlibc_pthread_setcancelstate(int state, int *oldstate)
{
	(void)state;
	if (oldstate) *oldstate = 1;   /* AIX PTHREAD_CANCEL_ENABLE (macros.facts) */
	return 0;
}

void __aixlibc_pthread_testcancel(void)
{
}

int __aixlibc_pthread_sigmask(int how, const void *set, void *old)
{
	return __k_sigprocmask(how, set, old) ? *__aix_current_td()->errno_loc : 0;
}

/* ---- the td table: one chain of every live descriptor ---- */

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
	/* The main descriptor is static (BSS: wake_pipe == {0,0}); give it the
	 * same -1 sentinel a created td gets, so a main-thread futex wait creates
	 * its wake pipe lazily instead of reading fd 0. start() registers the main
	 * td before main() runs, so this precedes any wait. */
	if (td == &__aix_thread0_s)
		td->wake_pipe[0] = td->wake_pipe[1] = -1;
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

/* Recycled descriptors (Task 3 lifecycle hardening). A finished td is never
 * freed: its memory stays mapped, so a late kernel errno write through
 * td->errno_loc cannot hit freed memory, and a detached-while-running thread
 * can recycle itself instead of leaking. __aix_td_alloc reuses a recycled td,
 * releasing the stale stack and wake pipe and resetting the live fields. */
static struct aix_td *td_freelist;

struct aix_td *__aix_td_alloc(void)
{
	__lock(&__thread_list_lock);
	struct aix_td *td = td_freelist;
	if (td)
		td_freelist = td->next;
	__unlock(&__thread_list_lock);
	if (td) {
		/* Death gate. A td can be put while its thread is still running
		 * its exit tail on the stack: the joiner or detacher puts it as
		 * soon as state=1 is visible, and a detached thread puts itself
		 * just before thread_terminate -- the tail (futex_wake, the
		 * reclaim, the terminate stub frame) all still run on this
		 * stack. Releasing the stack now would unmap it under the old
		 * owner, and the fresh mmap usually returns the same region:
		 * the new thread would run on the old owner's live stack and
		 * the two would corrupt each other's frames (the threads
		 * flake: SIGILL at pc 0). Wait until the kernel thread is
		 * gone before releasing the stack. thread_kill(id, 0) checks
		 * existence without signalling (ESRCH once thread_terminate
		 * has run); the kernel marks the thread dead as its last
		 * guest-stack operation, so a dead verdict means the stack is
		 * never touched again. The AIX sig-0 existence contract is
		 * *(assumed)* -- not yet observed on the VM (see
		 * docs/abi/aixlibc.md); the spin cap only guards a platform
		 * whose thread_kill(0) never reports death: then the stack is
		 * leaked rather than unmapped under a possibly-live thread. */
		long spins = 0;
		int dead = !td->ktid;   /* never started: no thread ever ran on it */
		if (!dead) {
			/* The ESRCH verdict is an internal signal: thread_kill sets
			 * errno on it, and a successful create must not alter the
			 * caller's errno (the tls check in tests/runtime/threads.c
			 * reads it). Save and restore around the poll. */
			int *ep = __aix_current_td()->errno_loc;
			int saved = *ep;
			while (!dead && ++spins < 100000)
				dead = __k_thread_kill(td->ktid, 0) != 0;
			*ep = saved;
		}
		if (td->stack) {
			if (dead)
				__k_munmap(td->stack, td->stacklen);
			td->stack = 0;
			td->stacklen = 0;
		}
		td->wake_pipe[0] = td->wake_pipe[1] = -1;
		td->errno_cell = 0;
		td->state = 0;
		td->join_state = 0;
		td->ktid = 0;
		td->rval = 0;
	} else {
		td = calloc(1, sizeof *td);
	}
	if (td) {
		/* The embedded musl descriptor, as start() sets the main one: musl
		 * code reached from a worker reads it through __pthread_self()
		 * (CURRENT_LOCALE, e.g. nl_langinfo). A recycled td is cleared
		 * first so nothing (a uselocale, h_errno) leaks to the next owner. */
		memset(&td->td, 0, sizeof td->td);
		td->td.self = &td->td;
		td->td.prev = td->td.next = &td->td;
		td->td.detach_state = DT_JOINABLE;
		td->td.locale = &libc.global_locale;
		td->td.robust_list.head = &td->td.robust_list.head;
		td->td_magic = AIX_TD_MAGIC;
	}
	return td;
}

void __aix_td_free(struct aix_td *td)
{
	/* create() error paths: the td was never registered, but it may be a
	 * recycled one. Recycling handles both (the table unlink is a no-op when
	 * the td is not in the table). */
	__aix_td_put(td);
}

void __aix_td_put(struct aix_td *td)
{
	__lock(&__thread_list_lock);
	td_put_locked(td);
	__unlock(&__thread_list_lock);
}

static void td_put_locked(struct aix_td *td)
{
	struct aix_td **pp = &td_table;
	while (*pp && *pp != td)
		pp = &(*pp)->next;
	if (*pp)
		*pp = td->next;
	/* The thread is finished: close its wake pipe (no fd leak) and restore
	 * the -1 sentinel. The stack stays attached; __aix_td_alloc releases it
	 * on reuse, by which point the old thread is long gone. */
	/* A futex waker that already unlinked this thread's node may still be
	 * about to write its byte (futex.c): wait for it, so the fds are not
	 * closed -- and possibly reused by another open -- under that write. */
	while (td->wake_pending)
		a_spin();
	if (td->wake_pipe[0] != -1) {
		__k_close(td->wake_pipe[0]);
		__k_close(td->wake_pipe[1]);
		td->wake_pipe[0] = td->wake_pipe[1] = -1;
	}
	td->next = td_freelist;
	td_freelist = td;
}

/* Reclaim a detached td exactly once. join_state: 0 joinable, 1 joined,
 * 2 detached, 3 reclaimed. The caller that wins the 2->3 claim puts it, so
 * detach (thread already finished) and the exit path (thread finishes after
 * detach) can never both put the same td. musl's a_cas returns the OLD
 * value, so winning the claim is a read of 2. */
static void td_reclaim_detached(struct aix_td *td)
{
	if (a_cas(&td->join_state, 2, 3) == 2)
		__aix_td_put(td);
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
#define ON_CLAIM(o) ((volatile int *)((long *)(o) + 7))  /* a_cas claim: 0 unclaimed, 1 claimed */
#define ON_DONE(o) ((volatile int *)((long *)(o) + 6))   /* 4-byte done flag (the futex word) */
#define SP_LOCK(s) ((volatile int *)(s))

int __aixlibc_pthread_mutex_init(void *m, const void *attr)
{
	long *w = m;
	(void)attr;              /* Task 4 reads the mutex attributes */
	/* Always clear the lock word: init may be handed storage whose flag
	 * word happens to read 2. A static initializer's lock word is 0. */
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
	/* Task 3: waiters futex-wait on the done word instead of spinning. The
	 * first caller claims the run with an LL/SC CAS (no spinlock is held
	 * across fn); everyone else blocks on done until the runner publishes it.
	 * The done word is a 4-byte word so the futex end agrees on both
	 * endiannesses (the seq-word lesson below, applied here too). */
	volatile int *done = ON_DONE(o);
	volatile int *claim = ON_CLAIM(o);
	if (*done) {
		a_barrier();               /* acquire: see fn's writes */
		return 0;
	}
	if (!a_cas(claim, 0, 1)) {
		fn();
		a_barrier();               /* release: fn's writes before done */
		*done = 1;
		a_barrier();               /* publish done before the wake */
		__aix_futex_wake((int *)done, 0x7fffffff);
	} else {
		while (!*done)
			__aix_futex_wait((int *)done, 0, 0);
		a_barrier();               /* acquire: see fn's writes */
	}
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

/* ---- cond on AIX words ----
 *
 * pthread_cond_t is 48 B with the static-init flag word[4]=2 (Task 0). The
 * live state is a sequence number: callers hold the mutex across the wait
 * (POSIX), and a waiter records the seq, drops the mutex, and futex-waits
 * while the seq is unchanged; a signaler bumps the seq and wakes. The seq is
 * a 4-byte word (the low-addressed half of word[5]) so the futex end reads
 * the same bytes the writer updates on both endiannesses.
 *
 * Why not the brief's literal `w[5]++` with a futex on `(int *)(w + 5)`:
 * aixemu (and AIX) are big-endian (measured: a 64-bit 1 reads as half[0]=0,
 * half[1]=1), so `(int *)(w + 5)` is the HIGH half of word[5], which stays 0
 * for every realistic seq. The futex recheck `*addr != val` would then never
 * match for seq > 0 and cond_wait would spin instead of blocking. Using one
 * 4-byte word for both the increment and the futex (the same convention as
 * the mutex/once lock words above) makes the two ends agree on either
 * endianness. The protocol, the word, and the mutex discipline are the
 * brief's; only the access width is forced. */
#define CV_SEQ(c) ((volatile int *)((long *)(c) + 5))

int __aixlibc_pthread_cond_init(void *c, const void *attr)
{
	long *w = c;
	(void)attr;              /* Task 4 reads the cond attributes */
	/* Reset the live words whatever the flag word holds: a stale flag
	 * must not keep a stale seq. The static-init flag itself is kept. */
	long flag = w[4];
	for (int i = 0; i < 6; i++) w[i] = 0;   /* zero the words: seq = 0 */
	if (flag == 2) w[4] = 2;
	return 0;
}

int __aixlibc_pthread_cond_destroy(void *c) { (void)c; return 0; }

int __aixlibc_pthread_cond_signal(void *c)
{
	volatile int *sq = CV_SEQ(c);
	*sq = *sq + 1;
	__aix_futex_wake((int *)sq, 1);
	return 0;
}

int __aixlibc_pthread_cond_broadcast(void *c)
{
	volatile int *sq = CV_SEQ(c);
	*sq = *sq + 1;
	__aix_futex_wake((int *)sq, 0x7fffffff);
	return 0;
}

int __aixlibc_pthread_cond_wait(void *c, void *m)
{
	volatile int *sq = CV_SEQ(c);
	int seq = *sq;
	__aixlibc_pthread_mutex_unlock(m);
	while (*sq == seq)
		__aix_futex_wait((int *)sq, seq, 0);
	__aixlibc_pthread_mutex_lock(m);
	return 0;
}

int __aixlibc_pthread_cond_timedwait(void *c, void *m, const struct timespec *absts)
{
	volatile int *sq = CV_SEQ(c);
	int seq = *sq;
	__aixlibc_pthread_mutex_unlock(m);
	for (;;) {
		if (*sq != seq) {
			__aixlibc_pthread_mutex_lock(m);
			return 0;
		}
		/* Absolute deadline -> relative, per iteration (the clock is computed
		 * from the time base, docs/abi/aixlibc.md § Clocks; no syscall). */
		struct timespec now, rel;
		clock_gettime(CLOCK_REALTIME, &now);
		rel.tv_sec = absts->tv_sec - now.tv_sec;
		rel.tv_nsec = absts->tv_nsec - now.tv_nsec;
		if (rel.tv_nsec < 0) { rel.tv_sec--; rel.tv_nsec += 1000000000L; }
		if (rel.tv_sec < 0 || (rel.tv_sec == 0 && rel.tv_nsec <= 0)) {
			__aixlibc_pthread_mutex_lock(m);
			return ETIMEDOUT;
		}
		__aix_futex_wait((int *)sq, seq, &rel);
		/* Woken or timed out: loop and re-check the seq / deadline. */
	}
}

/* ---- rwlock on AIX words ----
 *
 * pthread_rwlock_t is 80 B with the static-init flag word[0]=2 (Task 0). Live
 * state (our choice; the facts pin only the size and the flag word): a
 * writer-held flag and reader count, both 4-byte words, plus a small spinlock
 * that serialises the count/flag updates (the brief's "small lock independent
 * of the td table"). A reader increments the count under the spinlock and
 * futex-waits on the writer flag while a writer holds it; a writer takes the
 * flag only when no reader is present. The futex word is the writer flag, so
 * the waiter's predicate and the futex word are the same word (no lost
 * wakeup). v1 limitation: a writer whose wait finds only readers present
 * spins re-checking under the spinlock until they drain (correct, but it does
 * not block); there is no reader/writer priority or fairness. */
#define RW_WRHELD(r) ((volatile int *)((long *)(r) + 1))
#define RW_READERS(r) ((volatile int *)((long *)(r) + 2))
#define RW_SP(r) ((volatile int *)((long *)(r) + 3))

int __aixlibc_pthread_rwlock_init(void *r, const void *attr)
{
	long *w = r;
	(void)attr;
	/* Reset the live words whatever the flag word holds: a stale flag
	 * must not keep stale lock state. The static-init flag itself is kept. */
	for (int i = 1; i < 10; i++) w[i] = 0;
	if (w[0] != 2) w[0] = 0;
	return 0;
}

int __aixlibc_pthread_rwlock_destroy(void *r) { (void)r; return 0; }

int __aixlibc_pthread_rwlock_rdlock(void *r)
{
	for (;;) {
		__lock(RW_SP(r));
		if (*RW_WRHELD(r)) {
			__unlock(RW_SP(r));
			__aix_futex_wait((int *)RW_WRHELD(r), 1, 0);
			continue;
		}
		(*RW_READERS(r))++;
		__unlock(RW_SP(r));
		if (!*RW_WRHELD(r))
			return 0;
		/* Defensive back-off (a writer cannot take the flag while a reader
		 * is counted, so this does not trigger in practice). */
		__lock(RW_SP(r));
		(*RW_READERS(r))--;
		int last = (*RW_READERS(r) == 0);
		__unlock(RW_SP(r));
		if (last)
			__aix_futex_wake((int *)RW_WRHELD(r), 0x7fffffff);
		__aix_futex_wait((int *)RW_WRHELD(r), 1, 0);
	}
}

int __aixlibc_pthread_rwlock_wrlock(void *r)
{
	for (;;) {
		__lock(RW_SP(r));
		if (*RW_READERS(r) == 0 && !*RW_WRHELD(r)) {
			*RW_WRHELD(r) = 1;
			__unlock(RW_SP(r));
			return 0;
		}
		__unlock(RW_SP(r));
		__aix_futex_wait((int *)RW_WRHELD(r), 1, 0);
	}
}

int __aixlibc_pthread_rwlock_tryrdlock(void *r)
{
	__lock(RW_SP(r));
	if (*RW_WRHELD(r)) {
		__unlock(RW_SP(r));
		return EBUSY;
	}
	(*RW_READERS(r))++;
	__unlock(RW_SP(r));
	if (!*RW_WRHELD(r))
		return 0;
	__lock(RW_SP(r));
	(*RW_READERS(r))--;
	__unlock(RW_SP(r));
	return EBUSY;
}

int __aixlibc_pthread_rwlock_trywrlock(void *r)
{
	__lock(RW_SP(r));
	if (*RW_READERS(r) == 0 && !*RW_WRHELD(r)) {
		*RW_WRHELD(r) = 1;
		__unlock(RW_SP(r));
		return 0;
	}
	__unlock(RW_SP(r));
	return EBUSY;
}

int __aixlibc_pthread_rwlock_unlock(void *r)
{
	__lock(RW_SP(r));
	if (*RW_WRHELD(r)) {
		*RW_WRHELD(r) = 0;
		__unlock(RW_SP(r));
		__aix_futex_wake((int *)RW_WRHELD(r), 0x7fffffff);
		return 0;
	}
	if (*RW_READERS(r) > 0)
		(*RW_READERS(r))--;
	int last = (*RW_READERS(r) == 0);
	__unlock(RW_SP(r));
	if (last)   /* the last reader out wakes a waiting writer */
		__aix_futex_wake((int *)RW_WRHELD(r), 0x7fffffff);
	return 0;
}

/* ---- barrier on AIX words ----
 *
 * pthread_barrier_t is 40 B with no static-initializer macro (Task 0), so it
 * must be set up with barrier_init. Live state (our choice): arrival count,
 * generation and expected count, each a 4-byte word, plus a small spinlock.
 * The last arriver to complete a generation resets the count, bumps the
 * generation and wakes everyone; the others futex-wait on the generation
 * until it changes. v1 returns 0 for every arriver (no
 * PTHREAD_BARRIER_SERIAL_THREAD designation). */
#define BR_COUNT(b) ((volatile int *)((long *)(b) + 1))
#define BR_GEN(b) ((volatile int *)((long *)(b) + 2))
#define BR_EXPECT(b) ((volatile int *)((long *)(b) + 3))
#define BR_SP(b) ((volatile int *)((long *)(b) + 4))

int __aixlibc_pthread_barrier_init(void *b, const void *attr, unsigned int count)
{
	(void)attr;
	if (!count) return EINVAL;
	long *w = b;
	for (int i = 0; i < 5; i++) w[i] = 0;
	*BR_EXPECT(b) = (int)count;
	return 0;
}

int __aixlibc_pthread_barrier_destroy(void *b) { (void)b; return 0; }

int __aixlibc_pthread_barrier_wait(void *b)
{
	__lock(BR_SP(b));
	int gen = *BR_GEN(b);
	if (++(*BR_COUNT(b)) == *BR_EXPECT(b)) {
		*BR_COUNT(b) = 0;
		*BR_GEN(b) = gen + 1;
		__unlock(BR_SP(b));
		__aix_futex_wake((int *)BR_GEN(b), 0x7fffffff);
		return 0;
	}
	__unlock(BR_SP(b));
	while (*BR_GEN(b) == gen)
		__aix_futex_wait((int *)BR_GEN(b), gen, 0);
	return 0;
}

/* ---- kernel thread for __clone (Task 3 Step 5) ----
 *
 * Builds a tstate like __aixlibc_pthread_create but with gpr13 = 0 (no thread
 * pointer: __aix_current_td falls back to the main descriptor) and
 * errnop_addr = 0 (the kernel stores errno in the shared/main cell). Returns
 * the kernel thread id or -errno. The cloned function must not return (musl's
 * __clone contract). Nothing in v1 calls __clone yet; this completes the hook
 * set. A setstate failure leaks the reserved kernel id slot, as pthread_create's
 * error paths do (Task 1 limitation (c)). */
long __aix_kernel_thread_run(void **desc, void *arg, char *stack, size_t len)
{
	__aix_lock_threads();
	long ktid = __k_thread_create(0, 0);
	if (ktid < 0)
		return -*__aix_current_td()->errno_loc;
	unsigned char ts[904] = {0};   /* tstate: 904 B, iar at 264, errnop at 576 */
	unsigned long *gpr = (unsigned long *)ts;
	gpr[1] = ((unsigned long)stack + len - 256) & ~15UL;
	void **tdesc = (void **)desc;
	gpr[2] = (unsigned long)tdesc[1];        /* the function's TOC */
	gpr[3] = (unsigned long)arg;
	gpr[13] = 0;                             /* shared TP: no td */
	*(unsigned long *)(ts + 264) = (unsigned long)tdesc[0];  /* iar */
	/* errnop_addr (ts + 576) stays 0: the kernel uses the shared errno. */
	int r = __k_thread_setstate(ktid, (void *)ts, 0);
	if (r)
		return -*__aix_current_td()->errno_loc;
	return ktid;
}
