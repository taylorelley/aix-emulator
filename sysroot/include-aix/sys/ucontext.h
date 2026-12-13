/* AIX exposes the user-context interface through <sys/ucontext.h>; AIX ships
 * <ucontext.h> as a thin alias for this file (guard _H_UCONTEXT), which our
 * ucontext.h mirrors.
 *
 * ucontext_t / mcontext_t are the AIX layouts already defined in
 * <bits/signal.h> and regression-checked by sysroot/abi/sigcontext.spec
 * (21/21) and extctx.spec (10/10): ucontext_t embeds struct __jmpbuf
 * (struct __context64: gpr[32], msr/iar/lr/ctr, cr/xer/fpscr, fpr[32], ...)
 * plus the signal mask, stack, uc_link and the __extctx vector-state pointer.
 *
 * The four context functions are declared here with ucontext_t * (the AIX
 * prototype shape). libc provides them as ENOSYS stubs (libc/src/aix/
 * context.c): the register/vector save-and-restore contract is not documented
 * in the AIX headers and no consumer is measured to need these calls, so they
 * are stubbed rather than given invented semantics. Contracts *(assumed)* --
 * see docs/abi/aixlibc.md.
 *
 * aixkit; declarations follow the AIX 7.2 TL4 SP2 sys/ucontext.h interface.
 */
#ifndef _H_SYS_UCONTEXT
#define _H_SYS_UCONTEXT

#include <signal.h>   /* ucontext_t (struct __ucontext) via bits/signal.h */

/* Declared exactly when ucontext_t is available (same feature gate as
 * bits/signal.h); features.h selects _XOPEN_SOURCE/_BSD_SOURCE by default,
 * as AIX exposes these under _XOPEN_SOURCE_EXTENDED. */
#if defined(_POSIX_SOURCE) || defined(_POSIX_C_SOURCE) \
 || defined(_XOPEN_SOURCE) || defined(_GNU_SOURCE) || defined(_BSD_SOURCE)

#ifdef __cplusplus
extern "C" {
#endif

int  getcontext(ucontext_t *);
int  setcontext(const ucontext_t *);
void makecontext(ucontext_t *, void (*)(), int, ...);
int  swapcontext(ucontext_t *, const ucontext_t *);

#ifdef __cplusplus
}
#endif

#endif /* feature gate */
#endif /* _H_SYS_UCONTEXT */
