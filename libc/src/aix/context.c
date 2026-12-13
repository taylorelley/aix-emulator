/* aixlibc: the four user-context functions declared by AIX <sys/ucontext.h>
 * (getcontext, setcontext, makecontext, swapcontext).
 *
 * On AIX these save and restore a full machine context -- the 32 GPRs, the
 * MSR/IAR/LR/CTR, CR/XER/FPSCR, the 32 FPRs, the VMX/VSX vector state (via
 * ucontext_t.__extctx) and the signal mask -- in the ucontext_t layout that
 * lives in <bits/signal.h> (regression-checked: sysroot/abi/sigcontext.spec
 * 21/21, extctx.spec 10/10).
 *
 * The save/restore *contract* is not documented in the AIX headers (they give
 * only the prototypes), context manipulation is intricate and easy to get
 * subtly wrong, and no consumer in the tree is measured to call these (the
 * M4 signal probes fill the context in the kernel, not through libc). Rather
 * than invent semantics, they are provided as ENOSYS stubs so that a program
 * which calls them links and runs but learns the operation is unavailable --
 * the honest default for undocumented behaviour (TODO #4; the *(assumed)*
 * convention in docs/abi/aixlibc.md).
 *
 * Return values follow the POSIX shape implied by the prototypes: the int
 * returning calls set errno = ENOSYS and return -1; the void makecontext can
 * only signal failure through errno. Contracts *(assumed)*.
 */
#include <errno.h>
#include <sys/ucontext.h>   /* ucontext_t + the four prototypes */

int getcontext(ucontext_t *uc)
{
	(void)uc;
	errno = ENOSYS;
	return -1;
}

int setcontext(const ucontext_t *uc)
{
	(void)uc;
	errno = ENOSYS;
	return -1;
}

void makecontext(ucontext_t *uc, void (*fn)(void), int argc, ...)
{
	(void)uc;
	(void)fn;
	(void)argc;
	errno = ENOSYS;
}

int swapcontext(ucontext_t *oucp, const ucontext_t *ucp)
{
	(void)oucp;
	(void)ucp;
	errno = ENOSYS;
	return -1;
}
