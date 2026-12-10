/* M5 task 5 (32-bit) execution probe: the _sigaction kernel call through the
 * loader -- AIX struct sigaction round-trip + kernel-call wiring.
 *
 * The guest libc's sigaction() is musl's, which routes to SYS_rt_sigaction and
 * returns ENOSYS, so k_sigaction is unreachable via the libc. This probe calls
 * the _sigaction kernel import DIRECTLY (the k32kcall .imp pattern) to exercise
 * the loader's AIX-side struct sigaction handling and the rt_sigaction kernel
 * call (SYS_rt_sigaction = 173 at both widths).
 *
 * AIX 32-bit struct sigaction = {handler @0 (4), sigset_t sa_mask @4 (8),
 * int sa_flags @12} = 16 bytes (AIX sys/signal.h struct sigaction32 -- the same
 * layout proc.c's SA_SIZE/SA_MASK_OFF/SA_FLAGS_OFF encode).
 *
 * WHAT THIS DOES NOT COVER (disclosed per the task): the kernel-call sa_mask
 * OFFSET is not observable from the guest. k_sigaction fills oact from the
 * loader's OWN shadow arrays (handler[]/hmask[]/hflags[]), never from the
 * kernel, and the kernel's stored mask is only visible during signal delivery
 * (not exercised here; on_signal's guest-handler call is r2/TOC-suspect). The
 * offset's covering evidence is therefore source-correctness -- the lact layout
 * matches qemu's WIDTH-SPECIFIC struct target_sigaction (ppc64: mask@+24;
 * ppc32: 20-byte struct, mask@+12), cited in proc.c -- plus the suite staying
 * green. This probe pins the GUEST-SIDE path: the AIX struct layout, the shadow
 * round-trip, the kernel-call wiring (r==0), and EINVAL validation.
 *
 * Expected: "k32sa: done", exit 0. */
#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>

/* AIX 32-bit struct sigaction (proc.c's SA_SIZE 16 / SA_MASK_OFF 4 /
 * SA_FLAGS_OFF 12). */
struct sa32 {
	unsigned int handler; /* @0  */
	sigset_t mask;	/* @4  (8 bytes at 32-bit: losigs, hisigs) */
	int flags;	/* @12 */
};

extern long _sigaction(int sig, struct sa32 *act, struct sa32 *oact);

static int hfunc(int sig)
{
	(void)sig;
	return 0;
}

static int fail;

static void chk(int ok, const char *what, const char *fmt, ...)
{
	if (!ok)
		fail = 1;
	printf("%s %s: ", ok ? "PASS" : "FAIL", what);
	if (fmt) {
		va_list ap;
		va_start(ap, fmt);
		vprintf(fmt, ap);
		va_end(ap);
	}
	printf("\n");
}

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);
	struct sa32 a, o;
	long r;

	/* T0: the probe's struct matches the AIX 32-bit layout the loader uses. */
	chk(sizeof(struct sa32) == 16, "T0 sizeof(struct sigaction)==16", "%zu", sizeof(struct sa32));
	chk(offsetof(struct sa32, handler) == 0, "T0 handler @0", "%zu", offsetof(struct sa32, handler));
	chk(offsetof(struct sa32, mask) == 4, "T0 sa_mask @4", "%zu", offsetof(struct sa32, mask));
	chk(offsetof(struct sa32, flags) == 12, "T0 sa_flags @12", "%zu", offsetof(struct sa32, flags));

	/* T1: a fresh signal reads back as default / empty. */
	o.handler = 0xFFFFFFFFu;
	o.flags = -1;
	sigemptyset(&o.mask);
	errno = 0;
	r = _sigaction(SIGUSR1, 0, &o);
	chk(r == 0, "T1 read-back rc", "r=%ld errno=%d", r, errno);
	chk(o.handler == 0, "T1 initial handler is SIG_DFL", "%u", o.handler);
	chk(sigismember(&o.mask, SIGUSR1) == 0, "T1 initial mask empty", 0);
	chk(o.flags == 0, "T1 initial flags 0", "%d", o.flags);

	/* T2: install a known handler + mask + flags through the kernel call. */
	sigemptyset(&a.mask);
	chk(sigaddset(&a.mask, SIGUSR2) == 0, "T2 sigaddset(SIGUSR2)", 0);
	a.handler = (unsigned int)(long)&hfunc;
	a.flags = 0;
	errno = 0;
	r = _sigaction(SIGUSR1, &a, 0);
	chk(r == 0, "T2 install rc (kernel call succeeded)", "r=%ld errno=%d", r, errno);

	/* T3: read back -- handler, mask and flags must round-trip. */
	o.handler = 0;
	o.flags = -1;
	sigemptyset(&o.mask);
	errno = 0;
	r = _sigaction(SIGUSR1, 0, &o);
	chk(r == 0, "T3 read-back rc", "r=%ld errno=%d", r, errno);
	chk(o.handler == a.handler, "T3 handler round-trips", "got %u want %u", o.handler, a.handler);
	chk(sigismember(&o.mask, SIGUSR2) == 1, "T3 mask bit survives the round trip", 0);
	chk(sigismember(&o.mask, SIGUSR1) == 0, "T3 only the set bit is in the mask", 0);
	chk(o.flags == 0, "T3 flags round-trip", "got %d", o.flags);

	/* T4: an invalid signal number is rejected (EINVAL=22), not silently accepted. */
	errno = 0;
	r = _sigaction(0, &a, 0);
	chk(r == -1 && errno == 22, "T4 sig=0 rejected EINVAL", "r=%ld errno=%d", r, errno);
	errno = 0;
	r = _sigaction(99, &a, 0);
	chk(r == -1 && errno == 22, "T4 sig=99 rejected EINVAL", "r=%ld errno=%d", r, errno);

	if (fail) {
		printf("k32sa: FAIL\n");
		return 1;
	}
	printf("k32sa: done\n");
	return 0;
}