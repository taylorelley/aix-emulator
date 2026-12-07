/* setjmp family from libc.a(setjmp_64.o): values, locals, nesting, signal mask. */
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
static jmp_buf a; static sigjmp_buf b;
static int depth(int n) { if (n == 0) longjmp(a, 7); return depth(n - 1) + 1; }
int main(void) {
    int ok = 1; volatile int local = 5; volatile double f = 2.5;
    int r = setjmp(a);
    if (r == 0) { local = 6; f = 3.5; depth(50); }
    ok &= r == 7 && local == 6 && f == 3.5;
    if (setjmp(a) == 0) longjmp(a, 0); else ok &= 1;            /* 0 becomes 1 */
    sigset_t s; sigemptyset(&s); sigaddset(&s, SIGUSR1); sigprocmask(SIG_BLOCK, &s, 0);
    if (sigsetjmp(b, 1) == 0) {
        sigprocmask(SIG_UNBLOCK, &s, 0);
        siglongjmp(b, 1);
    }
    sigset_t cur; sigprocmask(SIG_SETMASK, 0, &cur);
    ok &= sigismember(&cur, SIGUSR1) == 1;                      /* mask restored */
    printf("%s setjmp (r=%d local=%d f=%.1f)\n", ok ? "OK" : "FAIL", r, local, f);
    return ok ? 0 : 1;
}
