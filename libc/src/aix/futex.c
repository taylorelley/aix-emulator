/* aixlibc: futex wait/wake emulation (SYS_futex FUTEX_WAIT / FUTEX_WAKE).
 *
 * AIX has no futex. Blocking waits are emulated with a global waiter table
 * and one lazily-created kernel pipe per thread (docs/abi/aixlibc.md; plan
 * Task 3). A waiter blocks reading one byte from its own pipe; a waker removes
 * the matching nodes from the table and writes one byte to each waiter's pipe.
 *
 * The lost-wakeup invariant is the whole game. A waiter checks *addr and
 * inserts its node in one atomic section under futex_table_lock; a waker
 * removes nodes under the same lock, and changes the futex word *before*
 * taking that lock. So either:
 *   - the waiter inserted its node before the waker's section, and the waker
 *     finds the node, unlinks it and writes a byte -- the waiter's subsequent
 *     read consumes that byte immediately; or
 *   - the waker's section (and its prior change of *addr) completed before the
 *     waiter's section, so the waiter's own check of *addr sees the new value
 *     and returns without waiting.
 * The table lock is a release/acquire pair (musl a_cas + sync), so the waker's
 * change of *addr is visible to the waiter's check in the second case. There
 * is no third ordering. Spurious wakeups are allowed (the musl futex contract);
 * callers re-check their predicate in a loop.
 *
 * The wake pipe is created before the node is inserted, so any waker that finds
 * the node also finds a valid write end (creating it afterwards would leave a
 * window where a waker writes to a not-yet-existing pipe).
 */
#include <errno.h>
#include <poll.h>
#include <time.h>
#include "lock.h"
#include "aix_td.h"
#include "kernel.h"

struct futex_node {
	struct futex_node *next;
	int *addr;
	struct aix_td *td;
};

static struct futex_node *futex_table;
static volatile int futex_table_lock;

/* Remove one specific node (the waiter's own). A waker may have unlinked it
 * already; then the walk simply finds nothing. */
static void futex_unlink(struct futex_node *node)
{
	__lock(&futex_table_lock);
	struct futex_node **pp = &futex_table;
	while (*pp && *pp != node)
		pp = &(*pp)->next;
	if (*pp)
		*pp = node->next;
	__unlock(&futex_table_lock);
}

/* Discard any bytes already queued on the thread's wake pipe, so a byte that
 * arrived after a timeout does not cause a spurious wakeup on the next wait. */
static void futex_drain(struct aix_td *td)
{
	char byte;
	struct pollfd pfd = { td->wake_pipe[0], POLLIN, 0 };
	while (__k__poll(&pfd, 1, 0) > 0 && (pfd.revents & POLLIN))
		if (__k_kread(td->wake_pipe[0], &byte, 1) != 1)
			break;
}

long __aix_futex_wait(int *addr, int val, const struct timespec *ts)
{
	struct aix_td *td = __aix_current_td();
	struct futex_node node = { 0, addr, td };
	char byte;

	/* Create the wake pipe lazily, before the node can be seen by a waker.
	 * One thread waits at a time, so its own pipe needs no lock. */
	if (td->wake_pipe[0] == -1) {
		if (__k_pipe(td->wake_pipe))
			return -EMFILE;
		/* Library-internal fds must not leak into an exec'd image.
		 * AIX F_SETFD 2, FD_CLOEXEC 1 (sysroot/abi/macros.facts). */
		__k_kfcntl(td->wake_pipe[0], 2, 1);
		__k_kfcntl(td->wake_pipe[1], 2, 1);
	}

	__lock(&futex_table_lock);
	if (*addr != val) {
		__unlock(&futex_table_lock);
		return 0;                     /* already changed: nothing to do */
	}
	node.next = futex_table;
	futex_table = &node;
	__unlock(&futex_table_lock);

	if (ts) {
		/* Timed wait: poll the read fd for the remaining time, converting
		 * the absolute deadline to a relative one on every iteration. */
		struct timespec deadline, now;
		clock_gettime(CLOCK_REALTIME, &deadline);
		deadline.tv_sec += ts->tv_sec;
		deadline.tv_nsec += ts->tv_nsec;
		if (deadline.tv_nsec >= 1000000000L) {
			deadline.tv_sec++;
			deadline.tv_nsec -= 1000000000L;
		}
		for (;;) {
			clock_gettime(CLOCK_REALTIME, &now);
			long long ns = (deadline.tv_sec - now.tv_sec) * 1000000000LL
				+ (deadline.tv_nsec - now.tv_nsec);
			if (ns <= 0) {
				futex_unlink(&node);
				futex_drain(td);
				return -ETIMEDOUT;
			}
			/* Round up: truncating a sub-millisecond remainder to 0
			 * would time out before the deadline. */
			long long ms = (ns + 999999) / 1000000;
			if (ms > 0x7fffffff) ms = 0x7fffffff;
			struct pollfd pfd = { td->wake_pipe[0], POLLIN, 0 };
			int r = __k__poll(&pfd, 1, (int)ms);
			if (r > 0 && (pfd.revents & POLLIN)) {
				if (__k_kread(td->wake_pipe[0], &byte, 1) == 1)
					break;        /* woken */
				break;                /* read failed: give up */
			}
			if (r < 0 && *td->errno_loc == EINTR)
				continue;             /* signal: retry */
			if (r == 0) {                 /* poll timed out */
				futex_unlink(&node);
				futex_drain(td);
				return -ETIMEDOUT;
			}
			break;                        /* hangup/error: give up */
		}
	} else {
		/* Block until a byte arrives. */
		for (;;) {
			struct pollfd pfd = { td->wake_pipe[0], POLLIN, 0 };
			int r = __k__poll(&pfd, 1, -1);
			if (r > 0 && (pfd.revents & POLLIN)) {
				__k_kread(td->wake_pipe[0], &byte, 1);
				break;                /* woken (or EOF: give up) */
			}
			if (r < 0 && *td->errno_loc == EINTR)
				continue;             /* signal: retry */
			break;                        /* hangup/error: give up */
		}
	}

	futex_unlink(&node);
	return 0;
}

long __aix_futex_wake(int *addr, int n)
{
	if (n <= 0)
		return 0;
	int woken = 0;
	struct aix_td *batch[32];
	while (woken < n) {
		int cnt = 0;
		__lock(&futex_table_lock);
		struct futex_node **pp = &futex_table;
		while (*pp && cnt < 32 && woken + cnt < n) {
			struct futex_node *nd = *pp;
			if (nd->addr == addr) {
				*pp = nd->next;
				/* Pin the waiter's pipe until our write is done: once
				 * its node is unlinked the waiter may time out and
				 * exit, and its td put closes the pipe (pthread.c
				 * td_put_locked waits for wake_pending to drain). */
				a_inc(&nd->td->wake_pending);
				batch[cnt++] = nd->td;
			} else
				pp = &nd->next;
		}
		__unlock(&futex_table_lock);
		/* Write one byte per woken waiter, outside the lock: writes never
		 * block (the pipe is empty), and a batch keeps the critical
		 * section short even for a broadcast. */
		for (int i = 0; i < cnt; i++) {
			if (batch[i]->wake_pipe[1] != -1) {
				char byte = 1;
				__k_kwrite(batch[i]->wake_pipe[1], &byte, 1);
			}
			a_dec(&batch[i]->wake_pending);
		}
		woken += cnt;
		if (cnt == 0)
			break;                    /* no more matching nodes */
	}
	return woken;
}
