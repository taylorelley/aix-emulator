/* Public sigaction() under aixlibc (the open libc): the guest calls the
 * public sigaction(), musl's __libc_sigaction routes it to SYS_rt_sigaction,
 * and aixlibc serves it with the _sigaction kernel call (which aixemu
 * already implements, including readback). The probe uses ONLY the public
 * API -- no kernel imports -- so it fails with ENOSYS while the open libc
 * has no SYS_rt_sigaction case, and passes once the case is wired.
 *
 * Interface facts used (build/sysroot/usr/include, the staged AIX headers
 * both the probe and musl compile against; sysroot/abi/macros.facts):
 *  - struct sigaction (AIX layout): handler/sa_sigaction union @0,
 *    sigset_t sa_mask @8 (4 words, signal s = bit s-1 of word 0),
 *    int sa_flags @40; 48 bytes.
 *  - Signal numbers and SA_* flags are AIX values: SIGSEGV 11, SIGUSR1 30,
 *    SA_SIGINFO 0x100; SEGV_MAPERR 50 (AIX's own SEGV si_code).
 *  - sigsetjmp/siglongjmp: public libc (sysroot libc.a(setjmp_64.o));
 *    the jmp_buf is treated as opaque (160 longs is ample for AIX's
 *    680-byte jmp_buf). savemask=1 is REQUIRED: siglongjmp out of a
 *    handler abandons the signal frame, so without a mask save the
 *    handler-time blocked-signal state leaks into the next fault
 *    (observed under aixemu; the ksigctx phases use the same pattern).
 *
 * Phases (each bounded; the probe never hangs -- every handler longjmps):
 *  P1  public sigaction(SIGSEGV, plain handler, NULL) installs; a deliberate
 *      read fault delivers SIGSEGV; the handler runs and siglongjmps back.
 *  P2  same signal with a SA_SIGINFO handler: the handler receives
 *      si_signo=SIGSEGV and si_code=SEGV_MAPERR (50).
 *  P3  sigprocmask/sigpending unaffected: SIGUSR1 blocked, raise() leaves
 *      it pending (sigpending reports it), unblocking delivers it.
 *  P4  oldact: the query form (act=NULL) reports the current handler;
 *      installing with oldact captures the previous handler+flags;
 *      restoring the captured oldact puts the previous (SA_SIGINFO) handler
 *      back, and it runs on a fresh fault.
 *
 * Build and run (host):
 *   build/aixkit/bin/aix-cc -O1 -Wall tests/aixemu/progs/ksigpub.c \
 *       -o /tmp/ksigpub
 * aixemu: AIXEMU_LIB=build/libc timeout 60 aixemu/aixemu /tmp/ksigpub
 * Expected: every phase prints OK; the final line is "ksigpub: done";
 * exit 0 only if every phase passed. */
#include <stdio.h>
#include <string.h>
#include <signal.h>
#include <setjmp.h>
#include <errno.h>
#include <unistd.h>

/* The handlers jump to the env of the phase that armed them (P4 restores
 * the P2 handler, so a per-handler fixed target would be stale). */
static long *jump_env;
static long envs[5][160];

static volatile int p1_ran, p1_sig;
static volatile int p2_ran, p2_sig, p2_signo, p2_code;
static volatile int p3_ran, p3_sig;
static volatile int p4_ran, p4_sig;

static void h1(int sig)
{
	p1_ran = 1; p1_sig = sig;
	siglongjmp(jump_env, 1);
}

static void h2(int sig, siginfo_t *si, void *uc)
{
	(void)uc;
	p2_ran = 1; p2_sig = sig; p2_signo = si->si_signo; p2_code = si->si_code;
	siglongjmp(jump_env, 1);
}

static void h3(int sig)
{
	p3_ran = 1; p3_sig = sig;
	siglongjmp(jump_env, 1);
}

static void h4(int sig)
{
	p4_ran = 1; p4_sig = sig;
	siglongjmp(jump_env, 1);
}

/* the faulting load lives in its own noinline function (ksigctx pattern) */
__attribute__((noinline))
static unsigned long fault_load(unsigned long *p) { return *(volatile unsigned long *)p; }

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);
	printf("ksigpub: public sigaction() probe (pid %ld)\n", (long)getpid());
	int fails = 0;

	/* P1: plain handler installed via the public API, fault delivery */
	{
		struct sigaction act;
		memset(&act, 0, sizeof act);
		act.sa_handler = h1;
		errno = 0;
		if (sigaction(SIGSEGV, &act, NULL)) {
			printf("FAIL P1 sigaction(SIGSEGV) r=-1 errno=%d (want 0)\n", errno);
			fails++;
		} else {
			jump_env = envs[0];
			if (sigsetjmp(envs[0], 1) == 0) {
				fault_load((unsigned long *)0xdead0000);
				printf("FAIL P1 fault_load returned (handler should have run)\n");
				fails++;
			} else if (p1_ran && p1_sig == SIGSEGV) {
				printf("OK P1 plain handler ran on fault (sig=%d)\n", p1_sig);
			} else {
				printf("FAIL P1 handler ran=%d sig=%d (want 1/%d)\n", p1_ran, p1_sig, SIGSEGV);
				fails++;
			}
		}
	}

	/* P2: SA_SIGINFO handler; siginfo carries signo and AIX's SEGV code */
	{
		struct sigaction act;
		memset(&act, 0, sizeof act);
		act.sa_sigaction = h2;
		act.sa_flags = SA_SIGINFO;
		errno = 0;
		if (sigaction(SIGSEGV, &act, NULL)) {
			printf("FAIL P2 sigaction(SIGSEGV, SA_SIGINFO) r=-1 errno=%d (want 0)\n", errno);
			fails++;
		} else {
			p2_ran = 0;
			jump_env = envs[1];
			if (sigsetjmp(envs[1], 1) == 0) {
				fault_load((unsigned long *)0xdead0000);
				printf("FAIL P2 fault_load returned (handler should have run)\n");
				fails++;
			} else if (p2_ran && p2_sig == SIGSEGV && p2_signo == SIGSEGV
			    && p2_code == SEGV_MAPERR) {
				printf("OK P2 SA_SIGINFO handler ran (sig=%d signo=%d si_code=%d)\n",
				       p2_sig, p2_signo, p2_code);
			} else {
				printf("FAIL P2 ran=%d sig=%d signo=%d si_code=%d (want 1/%d/%d/%d)\n",
				       p2_ran, p2_sig, p2_signo, p2_code, SIGSEGV, SIGSEGV, SEGV_MAPERR);
				fails++;
			}
		}
	}

	/* P3: sigprocmask/sigpending unaffected; blocked signal delivers on unblock */
	{
		sigset_t block, pend, empty;
		struct sigaction act;
		int ok = 1;
		memset(&act, 0, sizeof act);
		act.sa_handler = h3;
		errno = 0;
		if (sigaction(SIGUSR1, &act, NULL)) {
			printf("FAIL P3 sigaction(SIGUSR1) r=-1 errno=%d (want 0)\n", errno);
			ok = 0;
		}
		if (ok) {
			sigemptyset(&block);
			sigaddset(&block, SIGUSR1);
			errno = 0;
			if (sigprocmask(SIG_BLOCK, &block, NULL)) {
				printf("FAIL P3 sigprocmask(SIG_BLOCK) errno=%d\n", errno);
				ok = 0;
			}
		}
		if (ok) {
			errno = 0;
			if (raise(SIGUSR1)) {
				printf("FAIL P3 raise(SIGUSR1) errno=%d\n", errno);
				ok = 0;
			}
		}
		if (ok) {
			errno = 0;
			sigemptyset(&pend);
			if (sigpending(&pend)) {
				printf("FAIL P3 sigpending errno=%d\n", errno);
				ok = 0;
			} else if (!sigismember(&pend, SIGUSR1)) {
				printf("FAIL P3 SIGUSR1 not pending after blocked raise\n");
				ok = 0;
			}
		}
		if (ok) {
			p3_ran = 0;
			jump_env = envs[2];
			if (sigsetjmp(envs[2], 1) == 0) {
				/* unblock: the pending SIGUSR1 is delivered before
				 * sigprocmask returns; the handler longjmps here. */
				sigemptyset(&empty);
				errno = 0;
				if (sigprocmask(SIG_SETMASK, &empty, NULL))
					printf("FAIL P3 sigprocmask(SIG_SETMASK) errno=%d\n", errno);
				else
					printf("FAIL P3 handler did not run on unblock\n");
				ok = 0;
			} else if (p3_ran && p3_sig == SIGUSR1) {
				printf("OK P3 blocked raise -> sigpending -> unblock -> handler ran (sig=%d)\n",
				       p3_sig);
			} else {
				printf("FAIL P3 handler ran=%d sig=%d (want 1/%d)\n", p3_ran, p3_sig, SIGUSR1);
				ok = 0;
			}
		}
		if (!ok) {
			/* leave the mask clean for any later phase */
			sigemptyset(&empty);
			sigprocmask(SIG_SETMASK, &empty, NULL);
			fails++;
		}
	}

	/* P4: query form, oldact capture, install-verified, restore-and-run */
	{
		struct sigaction act, old, cur;
		int ok = 1;
		errno = 0;
		/* query form: act=NULL reports the current handler (h2 from P2) */
		memset(&cur, 0, sizeof cur);
		if (sigaction(SIGSEGV, NULL, &cur)) {
			printf("FAIL P4 sigaction(SIGSEGV, NULL, &cur) errno=%d\n", errno);
			ok = 0;
		} else if (cur.sa_sigaction != h2 || cur.sa_flags != SA_SIGINFO) {
			printf("FAIL P4 query: handler=%p flags=%x (want h2/%x)\n",
			       (void *)cur.sa_handler, cur.sa_flags, SA_SIGINFO);
			ok = 0;
		}
		/* install h4 (flags 0), capturing the previous (h2 + SA_SIGINFO),
		 * then query again so the later restore is not vacuous. The whole
		 * window is sigsetjmp-guarded: h4 longjmps to envs[4] if a stray
		 * delivery ever reaches it. */
		if (ok) {
			jump_env = envs[4];
			if (sigsetjmp(envs[4], 1) == 0) {
				memset(&act, 0, sizeof act);
				act.sa_handler = h4;
				memset(&old, 0, sizeof old);
				errno = 0;
				if (sigaction(SIGSEGV, &act, &old)) {
					printf("FAIL P4 sigaction(SIGSEGV, &act, &old) errno=%d\n", errno);
					ok = 0;
				} else if (old.sa_sigaction != h2 || old.sa_flags != SA_SIGINFO) {
					printf("FAIL P4 oldact: handler=%p flags=%x (want h2/%x)\n",
					       (void *)old.sa_handler, old.sa_flags, SA_SIGINFO);
					ok = 0;
				}
				if (ok) {
					memset(&cur, 0, sizeof cur);
					errno = 0;
					if (sigaction(SIGSEGV, NULL, &cur)) {
						printf("FAIL P4 post-install query errno=%d\n", errno);
						ok = 0;
					} else if (cur.sa_handler != h4 || cur.sa_flags != 0) {
						printf("FAIL P4 post-install query: handler=%p flags=%x (want h4/0)\n",
						       (void *)cur.sa_handler, cur.sa_flags);
						ok = 0;
					}
				}
				/* restore the captured oldact: h2 + SA_SIGINFO back */
				if (ok) {
					errno = 0;
					if (sigaction(SIGSEGV, &old, NULL)) {
						printf("FAIL P4 restore sigaction(SIGSEGV, &old) errno=%d\n", errno);
						ok = 0;
					}
				}
				if (ok)
					printf("OK P4 query + oldact capture + install-verified + restore\n");
			} else {
				printf("FAIL P4 stray signal during the install window\n");
				ok = 0;
			}
		}
		/* the restored handler runs on a fresh fault */
		if (ok) {
			p2_ran = 0;
			jump_env = envs[3];
			if (sigsetjmp(envs[3], 1) == 0) {
				fault_load((unsigned long *)0xdead0000);
				printf("FAIL P4 fault_load returned (handler should have run)\n");
				ok = 0;
			} else if (p2_ran && p2_sig == SIGSEGV && p2_signo == SIGSEGV
			    && p2_code == SEGV_MAPERR) {
				printf("OK P4 restored SA_SIGINFO handler ran on fault (sig=%d si_code=%d)\n",
				       p2_sig, p2_code);
			} else {
				printf("FAIL P4 restored handler: ran=%d sig=%d signo=%d code=%d (want 1/%d/%d/%d)\n",
				       p2_ran, p2_sig, p2_signo, p2_code, SIGSEGV, SIGSEGV, SEGV_MAPERR);
				ok = 0;
			}
		}
		if (!ok)
			fails++;
	}

	printf("ksigpub: done (%d phase failure%s)\n", fails, fails == 1 ? "" : "s");
	return fails ? 1 : 0;
}