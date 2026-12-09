/* M5 task 5 (32-bit) execution probe: sigprocmask() through the loader's
 * kernel emulation.
 *
 * AIX 32-bit sigset_t is EIGHT bytes -- two unsigned ints, losigs and hisigs,
 * with signal s at bit (s-1)%32 of word (s-1)/32 (AIX sys/signal.h's
 * SIGADDSET32; sysroot/abi/abi32/alltypes.facts). 64-bit AIX uses 32 bytes
 * with signal s at bit s-1 of word 0. A loader that reads the set as ONE
 * 64-bit quantity at 32-bit reads the HIGH word's bits as if they were the
 * low word's -- so a mask holding SIGUSR1 (low word) comes back empty.
 *
 * Linux ppc32's target sigset (qemu-ppc: TARGET_NSIG_BPW = 32, so two 32-bit
 * words) has the same two-word shape, and the kernel call carries sigsetsize
 * 8 at both widths.
 *
 * Expected: "k32sig: done", exit 0. */
#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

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
	sigset_t s, old, q, got;

	/* S0: the set the program builds is the width's own. */
	chk(sizeof(sigset_t) == (__SIZEOF_POINTER__ == 4 ? 8u : 32u), "S0 sizeof(sigset_t)",
	    "%zu", sizeof(sigset_t));

	/* S1: a mask with one signal in the LOW word (AIX SIGUSR1 = 16). */
	sigemptyset(&s);
	chk(sigaddset(&s, SIGUSR1) == 0, "S1 sigaddset(SIGUSR1)", "errno=%d", errno);
	chk(sigismember(&s, SIGUSR1) == 1, "S1 sigismember sees it", 0);

	int r = sigprocmask(SIG_SETMASK, &s, &old);
	chk(r == 0, "S1 sigprocmask(SIG_SETMASK)", "r=%d errno=%d", r, errno);
	chk(sigismember(&old, SIGUSR1) == 0, "S1 the previous mask was empty",
	    "ismember=%d", sigismember(&old, SIGUSR1));

	/* S2: read the mask back -- the bits must survive the round trip. */
	sigemptyset(&q);
	r = sigprocmask(SIG_SETMASK, &q, &got);
	chk(r == 0, "S2 sigprocmask read-back", "r=%d errno=%d", r, errno);
	chk(sigismember(&got, SIGUSR1) == 1, "S2 SIGUSR1 survived the round trip",
	    "ismember=%d", sigismember(&got, SIGUSR1));

	/* S3: two signals, one in each word. AIX real-time signals (SIGRTMIN 50)
	 * live in the HIGH word; a2l_tab has no Linux counterpart for them, so
	 * the emulator drops them -- recorded as an observation, not a failure. */
	sigemptyset(&s);
	sigaddset(&s, SIGUSR2);
	sigaddset(&s, SIGRTMIN);
	r = sigprocmask(SIG_SETMASK, &s, &old);
	chk(r == 0, "S3 sigprocmask two words", "r=%d errno=%d", r, errno);
	sigemptyset(&q);
	r = sigprocmask(SIG_SETMASK, &q, &got);
	chk(r == 0, "S3 read-back", "r=%d", r);
	chk(sigismember(&got, SIGUSR2) == 1, "S3 low-word signal survived",
	    "ismember=%d", sigismember(&got, SIGUSR2));
	printf("OBS S3 high-word (SIGRTMIN %d, no Linux mapping) preserved: %d\n",
	       SIGRTMIN, sigismember(&got, SIGRTMIN));

	/* S4: clear the mask again -- the empty set must be honoured, not read
	 * as "all signals". */
	sigemptyset(&q);
	r = sigprocmask(SIG_SETMASK, &q, &old);
	chk(r == 0, "S4 sigprocmask clear", "r=%d", r);
	sigemptyset(&q);
	r = sigprocmask(SIG_SETMASK, &q, &got);
	chk(sigismember(&got, SIGUSR1) == 0 && sigismember(&got, SIGUSR2) == 0,
	    "S4 mask is empty again", "usr1=%d usr2=%d",
	    sigismember(&got, SIGUSR1), sigismember(&got, SIGUSR2));

	if (fail) {
		printf("k32sig: FAIL\n");
		return 1;
	}
	printf("k32sig: done\n");
	return 0;
}