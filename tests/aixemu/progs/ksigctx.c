/* M4 fact-gathering, Area 1: signal delivery, ucontext contents, fault
 * recovery. Runs UNCHANGED on the AIX VM (IBM libc) and under aixemu with
 * the open libc (AIXEMU_LIB=build/libc); the two output streams are the
 * comparison M4 needs.
 *
 * Phases (each bounded, each prints OBS lines, the probe never hangs):
 *  P0  raise(SIGUSR2) with a plain (non-SA_SIGINFO) handler: delivery works.
 *  P1  fault-address discovery: which read addresses fault (handler catches
 *      them); the first faulting address is used by the later phases.
 *  P2  SIGSEGV + SA_SIGINFO: does the handler run, what do siginfo and the
 *      ucontext carry (gpr[0..3], sp, iar, lr, msr, cr), is the fault
 *      address exposed anywhere; then siglongjmp out (AIX recovery).
 *  P3  SIGSEGV handler that RETURNS: is the faulting instruction re-executed
 *      (re-fault) or is execution resumed? Counted, bounded at 3 entries.
 *  P4  SIGILL: which instruction words trap, and with which signal
 *      (SIGILL/SIGTRAP/SIGSEGV/SIGBUS all caught).
 *  P5  sigaltstack + SA_ONSTACK: does the handler actually run on the
 *      alternate stack (the handler records its own frame address and the
 *      ucontext sp; compare with the altstack range)?
 *  P6  default action: a forked child with SIGSEGV set to SIG_DFL faults;
 *      the parent prints the raw wait status (signal death vs exit status).
 *  P7  default action, untouched: a child forked before any sigaction is
 *      installed faults without ever calling sigaction -- under aixemu that
 *      is the loader's report-and-die path, on AIX a plain signal death.
 *  P8  default action, ASSERTED (this task's regression test): a second
 *      child forked before any sigaction is installed faults; the parent
 *      checks WIFSIGNALED + WTERMSIG=SIGSEGV and the probe's exit code
 *      reflects pass/fail (P7 only observes the same scenario).
 *  P9  a handler that advances uc iar past the faulting load and returns:
 *      execution resumes at the edited iar (asserted; the AIX side of this
 *      contract is *(assumed)* until the probe is re-run on the VM).
 *
 * Asserted (the exit code reflects them; the rest are observations): P2
 * handler ran with si_signo 11, si_code 50, si_addr at +24 and iar inside
 * fault_load; P5 sigaltstack installs and the handler runs on it; P8; P9.
 *
 * Interface facts used (docs/abi/aixemu.md, docs/abi/aixlibc.md,
 * sysroot/abi/sigcontext.facts, sysroot/abi/macros.facts):
 *  - _sigaction(sig, act, oact) kernel call; AIX struct sigaction 48 bytes:
 *    handler @0, sa_mask @8 (4 words), int sa_flags @40. SA_SIGINFO 0x100,
 *    SA_ONSTACK 0x1 (bits/signal.h).
 *  - ucontext_t 688 bytes: uc_mcontext @48; within it gpr[32] @0, msr @256,
 *    iar @264, lr @272, cr @288 (sigcontext.facts + bits/signal.h). So from
 *    the ucontext pointer: gpr[i] @48+8i, msr @304, iar @312, lr @320,
 *    cr @336.
 *  - siginfo_t 64 bytes: si_signo @0, si_errno @4, si_code @8 (aixemu.md).
 *  - AIX signal numbers: SIGILL 4, SIGTRAP 5, SIGBUS 10, SIGSEGV 11,
 *    SIGUSR2 31 (macros.facts).
 *  - sigsetjmp/siglongjmp: public libc on both platforms; jmp_buf treated
 *    as opaque (AIX jmp_buf is 680 bytes; 160 longs is ample).
 *
 * Build and run (host):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/ksigctx.c \
 *       -Wl,-bI:tests/aixemu/progs/ksigctx.imp -o /tmp/ksigctx
 * VM:   /tmp/ksigctx                      (via vm/remote.sh)
 * aixemu: AIXEMU_LIB=build/libc aixemu/aixemu /tmp/ksigctx
 * Expected: every phase prints its OBS lines and the final line is
 * "ksigctx: done"; exit 0 when every assertion above holds (other OBS lines
 * are compared by hand). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <setjmp.h>
#include <errno.h>
#include <unistd.h>
#include <sys/wait.h>

long _sigaction(int, void *, void *);

#define SIGILL_ 4
#define SIGTRAP_ 5
#define SIGBUS_ 10
#define SIGSEGV_ 11
#define SIGUSR2_ 31
#define SA_ONSTACK_ 0x1
#define SA_SIGINFO_ 0x100

struct aix_sigaction { unsigned long handler, mask[4]; int flags, pad; };

/* ucontext field offsets (see header comment) */
#define UC_GPR(i)  (*(unsigned long *)((char *)uc + 48 + 8 * (i)))
#define UC_MSRR    (*(unsigned long *)((char *)uc + 304))
#define UC_IAR     (*(unsigned long *)((char *)uc + 312))
#define UC_LR      (*(unsigned long *)((char *)uc + 320))
#define UC_CR      (*(unsigned int *)((char *)uc + 336))

static volatile long env_ran;          /* generic: handler reached its record */
static long jmp_envs[6][160];          /* P1..P5, P9; opaque jmp_bufs */

/* ---- P0: plain handler, raise() ---- */
static void h_plain(int sig) { (void)sig; env_ran = 1; }

/* ---- P1: fault discovery ---- */
static volatile int p1_faulted;
static volatile int p1_sig;
static void h_disc(int sig, void *si, void *uc)
{
	(void)si; (void)uc;
	p1_faulted = 1;
	p1_sig = sig;
	siglongjmp(jmp_envs[0], 1);
}

/* ---- P2: SIGSEGV + ucontext + siglongjmp ---- */
static volatile int p2_ran, p2_sig, p2_si[16], p2_gpr30_seen;
static volatile unsigned long p2_gpr[4], p2_iar, p2_lr, p2_msr, p2_cr, p2_sp;
static volatile int p2_si_addr_at = -1; /* siginfo word offset holding the fault addr */
static unsigned long p2_fa;             /* the fault address (set by main) */
static void h_segv(int sig, void *si, void *uc)
{
	int *spi = si;
	p2_ran = 1;
	p2_sig = sig;
	for (int i = 0; i < 16; i++)
		p2_si[i] = spi[i];
	p2_gpr[0] = UC_GPR(0); p2_gpr[1] = UC_GPR(1);
	p2_gpr[2] = UC_GPR(2); p2_gpr[3] = UC_GPR(3);
	p2_iar = UC_IAR; p2_lr = UC_LR; p2_msr = UC_MSRR; p2_cr = UC_CR;
	p2_sp = UC_GPR(1);
	/* is the fault address stored in any saved gpr? (scan 0..31, first) */
	for (int i = 0; i < 32; i++)
		if (UC_GPR(i) == p2_fa) {
			p2_gpr30_seen = i + 1;
			break;
		}
	/* does siginfo expose the fault address? (scan 64 bytes, 8-aligned) */
	for (int i = 0; i < 8; i++)
		if (*(unsigned long *)((char *)si + 8 * i) == p2_fa)
			p2_si_addr_at = 8 * i;
	siglongjmp(jmp_envs[1], 1);
}

/* the faulting load lives in its own noinline function so the probe can
 * check the ucontext iar against its text */
__attribute__((noinline))
static unsigned long fault_load(unsigned long *p) { return *(volatile unsigned long *)p; }

/* ---- P3: handler returns -> re-fault? ---- */
static volatile int p3_entries;
static void h_ret(int sig, void *si, void *uc)
{
	(void)sig; (void)si; (void)uc;
	p3_entries++;
	if (p3_entries >= 3)
		siglongjmp(jmp_envs[2], 1);
	/* else: return into the faulting instruction */
}

/* ---- P4: illegal instruction words ---- */
static volatile int p4_sig, p4_code;
static void h_ill(int sig, void *si, void *uc)
{
	(void)uc;
	p4_sig = sig;
	p4_code = ((int *)si)[2]; /* si_code @8 */
	siglongjmp(jmp_envs[3], 1);
}
#define EXEC_WORD(w) __asm__ volatile(".long " #w ::: "memory")

/* ---- P5: sigaltstack + SA_ONSTACK ---- */
static volatile unsigned long p5_sp;      /* ucontext sp at fault time */
static volatile unsigned long p5_frame;   /* the handler's own frame address */
static void h_onstack(int sig, void *si, void *uc)
{
	char probe;
	(void)sig; (void)si;
	p5_sp = UC_GPR(1);
	p5_frame = (unsigned long)&probe; /* where the handler actually runs */
	siglongjmp(jmp_envs[4], 1);
}

/* ---- P9: handler edits iar and returns ---- */
static volatile int p9_entries;
static void h_skip(int sig, void *si, void *uc)
{
	(void)sig; (void)si;
	if (++p9_entries > 1)
		siglongjmp(jmp_envs[5], 1); /* the edit was ignored: re-faulted */
	UC_IAR += 4; /* skip the faulting load (one instruction) */
}

static int fails;
static void ck(int ok, const char *what)
{
	if (!ok) {
		printf("FAIL %s\n", what);
		fails++;
	}
}

/* ---- install helper: AIX struct sigaction, kernel call ---- */
static int install(int sig, void *fn, int flags)
{
	struct aix_sigaction act;
	act.handler = (unsigned long)fn;
	memset(act.mask, 0, sizeof act.mask);
	act.flags = flags;
	act.pad = 0;
	return _sigaction(sig, &act, 0);
}

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);
	printf("ksigctx: M4 area-1 probe (pid %ld)\n", (long)getpid());

	/* P7 setup: fork BEFORE any handler is installed. The child never
	 * touches sigaction: a SIGSEGV there takes the platform's default
	 * action (AIX: die by signal; aixemu: the loader's report-and-die
	 * path). The child faults immediately; the parent reaps it at the
	 * end (P7 section). */
	pid_t p7_pid = fork();
	if (p7_pid == 0) {
		fault_load((unsigned long *)0xdead0000);
		_exit(0); /* unreachable if the fault kills */
	}

	/* P8 setup: a second child forked before any handler is installed, so
	 * its SIGSEGV takes the platform default action. The P8 phase ASSERTS
	 * that death is a real signal death (WIFSIGNALED + WTERMSIG=SIGSEGV);
	 * the probe's exit code reflects it. */
	pid_t p8_pid = fork();
	int p8_ok = 0;
	if (p8_pid == 0) {
		fault_load((unsigned long *)0xdead0000);
		_exit(0); /* unreachable if the fault kills */
	}

	/* P0: plain handler + raise */
	env_ran = 0;
	if (install(SIGUSR2_, h_plain, 0)) {
		printf("FAIL P0 _sigaction(SIGUSR2) errno=%d\n", errno);
		return 1;
	}
	errno = 0;
	int rr = raise(SIGUSR2_);
	printf("OBS P0 raise(SIGUSR2)=%d errno=%d handler_ran=%d (plain handler, no SA_SIGINFO)\n",
	       rr, errno, (int)env_ran);

	/* P1: fault-address discovery (read). The handler catches whatever
	 * faults; a candidate that does not fault simply continues. */
	static const unsigned long cands[] = {0x0, 0x1000, 0x30000, 0x100000, 0x1000000, 0xdead0000};
	unsigned long fa = 0;
	int have_fa = 0;
	if (install(SIGSEGV_, h_disc, SA_SIGINFO_)) {
		printf("FAIL P1 _sigaction(SIGSEGV) errno=%d\n", errno);
		return 1;
	}
	for (size_t i = 0; i < sizeof cands / sizeof cands[0]; i++) {
		p1_faulted = 0;
		if (sigsetjmp(jmp_envs[0], 1) == 0) {
			volatile unsigned long v = *(volatile unsigned long *)cands[i];
			printf("OBS P1 read @%lx: no fault (value %lx)\n", cands[i], v);
		} else {
			printf("OBS P1 read @%lx: FAULT sig=%d\n", cands[i], p1_sig);
			if (!have_fa) { fa = cands[i]; have_fa = 1; }
		}
	}
	if (!have_fa) {
		printf("FAIL P1 no faulting address found\n");
		return 1;
	}
	printf("OBS P1 fault address for later phases: %lx\n", fa);

	/* P2: SIGSEGV + SA_SIGINFO + ucontext + siglongjmp recovery */
	p2_ran = 0; p2_fa = fa;
	unsigned long entry = *(unsigned long *)(void *)&fault_load; /* fn ptr = descriptor */
	printf("OBS P2 fault_load text at %lx (checking iar containment)\n", entry);
	if (install(SIGSEGV_, h_segv, SA_SIGINFO_)) {
		printf("FAIL P2 _sigaction errno=%d\n", errno);
		return 1;
	}
	/* readback: does _sigaction report what we installed? */
	{
		struct aix_sigaction oact;
		memset(&oact, 0, sizeof oact);
		_sigaction(SIGSEGV_, 0, &oact);
		printf("OBS P2 readback: handler matches=%d flags=%x (want flags=%x)\n",
		       oact.handler == (unsigned long)h_segv, oact.flags, SA_SIGINFO_);
	}
	{
		volatile long marker;
		unsigned long sp_ref = (unsigned long)&marker;
		if (sigsetjmp(jmp_envs[1], 1) == 0) {
			unsigned long v = fault_load((unsigned long *)fa);
			printf("OBS P2 fault_load returned %lx (unexpected: handler should longjmp)\n", v);
			ck(0, "P2 fault recovered via the handler");
		} else {
			printf("OBS P2 handler ran=%d sig=%d\n", p2_ran, p2_sig);
			printf("OBS P2 siginfo: signo=%d errno=%d code=%d w3=%d w4=%d w5=%d w6=%d\n",
			       p2_si[0], p2_si[1], p2_si[2], p2_si[3], p2_si[4], p2_si[5], p2_si[6]);
			printf("OBS P2 siginfo words 7..15: %d %d %d %d %d %d %d %d %d\n",
			       p2_si[7], p2_si[8], p2_si[9], p2_si[10], p2_si[11], p2_si[12], p2_si[13], p2_si[14], p2_si[15]);
			printf("OBS P2 fault addr exposed in siginfo: %s\n",
			       p2_si_addr_at >= 0 ? "yes" : "no");
			if (p2_si_addr_at >= 0)
				printf("OBS P2   at siginfo byte offset %d\n", p2_si_addr_at);
			printf("OBS P2 ucontext gpr[0..3]=%lx %lx %lx %lx\n",
			       p2_gpr[0], p2_gpr[1], p2_gpr[2], p2_gpr[3]);
			printf("OBS P2 ucontext iar=%lx lr=%lx msr=%lx cr=%x\n",
			       p2_iar, p2_lr, p2_msr, (unsigned)p2_cr);
			printf("OBS P2 iar inside fault_load text: %s\n",
			       p2_iar >= entry && p2_iar < entry + 256 ? "yes" : "no");
			printf("OBS P2 ucontext sp=%lx (main frame ~%lx, delta %ld)\n",
			       p2_sp, sp_ref, (long)p2_sp - (long)sp_ref);
			printf("OBS P2 fault addr %lx found in saved gpr: %s\n", fa,
			       p2_gpr30_seen ? "yes" : "no");
			if (p2_gpr30_seen)
				printf("OBS P2   gpr[%d]\n", p2_gpr30_seen - 1);
			printf("OBS P2 recovered via siglongjmp\n");
			ck(p2_ran && p2_sig == SIGSEGV_ && p2_si[0] == SIGSEGV_, "P2 handler ran with SIGSEGV");
			ck(p2_si[2] == 50, "P2 si_code 50 (SEGV_MAPERR)");
			ck(p2_si_addr_at == 24, "P2 fault address at siginfo +24");
			ck(p2_iar >= entry && p2_iar < entry + 256, "P2 iar inside fault_load");
		}
	}

	/* P3: handler returns -> re-execute the faulting instruction? */
	p3_entries = 0;
	if (install(SIGSEGV_, h_ret, SA_SIGINFO_)) {
		printf("FAIL P3 _sigaction errno=%d\n", errno);
		return 1;
	}
	if (sigsetjmp(jmp_envs[2], 1) == 0) {
		fault_load((unsigned long *)fa);
		printf("OBS P3 fault_load returned after handler returns (no re-fault observed)\n");
	} else {
		printf("OBS P3 handler entries=%d (>=2 means the faulting instruction is re-executed; bounded at 3)\n",
		       p3_entries);
	}

	/* P4: illegal instruction words; catch ILL/TRAP/SEGV/BUS */
	for (int s = 0; s < 4; s++) {
		int sig = (int[]){SIGILL_, SIGTRAP_, SIGBUS_, SIGSEGV_}[s];
		if (install(sig, h_ill, SA_SIGINFO_)) {
			printf("FAIL P4 _sigaction(%d) errno=%d\n", sig, errno);
			return 1;
		}
	}
	{
		p4_sig = 0;
		if (sigsetjmp(jmp_envs[3], 1) == 0) {
			EXEC_WORD(0x00000000);
			printf("OBS P4 exec 0x00000000: no signal\n");
		} else
			printf("OBS P4 exec 0x00000000: sig=%d si_code=%d\n", p4_sig, p4_code);
		p4_sig = 0;
		if (sigsetjmp(jmp_envs[3], 1) == 0) {
			EXEC_WORD(0xffffffff);
			printf("OBS P4 exec 0xffffffff: no signal\n");
		} else
			printf("OBS P4 exec 0xffffffff: sig=%d si_code=%d\n", p4_sig, p4_code);
		p4_sig = 0;
		if (sigsetjmp(jmp_envs[3], 1) == 0) {
			EXEC_WORD(0x7fe00008); /* trap */
			printf("OBS P4 exec 0x7fe00008 (trap): no signal\n");
		} else
			printf("OBS P4 exec 0x7fe00008 (trap): sig=%d si_code=%d\n", p4_sig, p4_code);
	}

	/* P5: sigaltstack + SA_ONSTACK */
	{
		static char astk[1 << 16];
		stack_t ss, old;
		memset(&ss, 0, sizeof ss);
		ss.ss_sp = astk;
		ss.ss_size = sizeof astk;
		ss.ss_flags = 0;
		errno = 0;
		int r = sigaltstack(&ss, &old);
		printf("OBS P5 sigaltstack r=%d errno=%d old_flags=%d (SS_ONSTACK %d SS_DISABLE %d)\n",
		       r, errno, r == 0 ? old.ss_flags : -1, SS_ONSTACK, SS_DISABLE);
		ck(r == 0, "P5 sigaltstack installs");
		if (r == 0) {
			if (install(SIGSEGV_, h_onstack, SA_SIGINFO_ | SA_ONSTACK_)) {
				printf("FAIL P5 _sigaction errno=%d\n", errno);
				return 1;
			}
			p5_sp = 0;
			p5_frame = 0;
			if (sigsetjmp(jmp_envs[4], 1) == 0) {
				fault_load((unsigned long *)fa);
				printf("OBS P5 fault_load returned (unexpected)\n");
				ck(0, "P5 fault reached the handler");
			} else {
				int in_alt = p5_frame >= (unsigned long)astk &&
				    p5_frame < (unsigned long)(astk + sizeof astk);
				printf("OBS P5 ucontext sp=%lx, handler frame=%lx, altstack [%lx,%lx): ran on altstack: %s\n",
				       p5_sp, p5_frame, (unsigned long)astk,
				       (unsigned long)(astk + sizeof astk), in_alt ? "yes" : "no");
				ck(in_alt, "P5 handler ran on the alternate stack");
			}
			/* back to the normal stack for P6 */
			memset(&ss, 0, sizeof ss);
			ss.ss_flags = SS_DISABLE;
			sigaltstack(&ss, 0);
		}
	}

	/* P6: default action for SIGSEGV in a forked child */
	{
		pid_t pid = fork();
		if (pid == 0) {
			/* child: SIG_DFL, then fault */
			struct aix_sigaction act;
			act.handler = 0; /* SIG_DFL */
			memset(act.mask, 0, sizeof act.mask);
			act.flags = 0;
			act.pad = 0;
			_sigaction(SIGSEGV_, &act, 0);
			fault_load((unsigned long *)fa);
			_exit(0); /* unreachable if the fault kills */
		}
		if (pid < 0) {
			printf("OBS P6 fork failed errno=%d\n", errno);
		} else {
			int st = 0;
			waitpid(pid, &st, 0);
			printf("OBS P6 child raw wait status=%x (0x%x)\n", st, st);
			printf("OBS P6 WIFEXITED=%d WIFSIGNALED=%d WTERMSIG=%d WEXITSTATUS=%d\n",
			       WIFEXITED(st), WIFSIGNALED(st), WTERMSIG(st), WEXITSTATUS(st));
		}
	}

	/* P7: reap the child forked at startup (no handler ever installed) */
	if (p7_pid < 0) {
		printf("OBS P7 fork failed errno=%d\n", errno);
	} else {
		int st = 0;
		waitpid(p7_pid, &st, 0);
		printf("OBS P7 child (no handler ever installed) raw wait status=%x (0x%x)\n", st, st);
		printf("OBS P7 WIFEXITED=%d WIFSIGNALED=%d WTERMSIG=%d WEXITSTATUS=%d\n",
		       WIFEXITED(st), WIFSIGNALED(st), WTERMSIG(st), WEXITSTATUS(st));
	}

	/* P8: assert the default action is a real signal death (WIFSIGNALED +
	 * WTERMSIG=SIGSEGV), not an exit status. The probe's exit code reflects
	 * this. */
	if (p8_pid < 0) {
		printf("OBS P8 fork failed errno=%d\n", errno);
	} else {
		int st = 0;
		waitpid(p8_pid, &st, 0);
		p8_ok = WIFSIGNALED(st) && WTERMSIG(st) == SIGSEGV_;
		printf("OBS P8 child (no handler) raw wait status=%x (0x%x) WIFSIGNALED=%d WTERMSIG=%d -> %s\n",
		       st, st, WIFSIGNALED(st), WTERMSIG(st), p8_ok ? "PASS" : "FAIL");
	}

	/* P9: a handler's iar edit is honoured on return */
	p9_entries = 0;
	if (install(SIGSEGV_, h_skip, SA_SIGINFO_)) {
		printf("FAIL P9 _sigaction errno=%d\n", errno);
		return 1;
	}
	if (sigsetjmp(jmp_envs[5], 1) == 0) {
		fault_load((unsigned long *)fa);
		printf("OBS P9 resumed after the faulting load (entries=%d)\n", p9_entries);
		ck(p9_entries == 1, "P9 handler ran once");
	} else {
		printf("OBS P9 re-faulted: the iar edit was not honoured\n");
		ck(0, "P9 iar edit honoured");
	}

	printf("ksigctx: done\n");
	return p8_ok && !fails ? 0 : 1;
}
