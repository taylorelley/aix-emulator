/*
 * libc.a static member: setjmp family for 64-bit AIX. Original implementation
 * (aixkit); generated register sequences, see tools history. jmp_buf is the
 * AIX-sized long[85]; its layout is private to this file:
 *   0 r1, 8 r2 (TOC), 16 LR, 24 CR, 32 r13-r31, 184 f14-f31,
 *   328 mask-saved flag, 336 saved signal mask (sigset_t, 32 bytes).
 * As on AIX, setjmp/longjmp save and restore the signal mask; _setjmp/_longjmp
 * do not; sigsetjmp saves it when asked.
 * Assumes no live vector (VMX) state across the call (AIX default vector ABI).
 */
typedef struct { unsigned long b[4]; } sigset_t_;
extern int sigprocmask(int, const sigset_t_ *, sigset_t_ *);
#define SIG_SETMASK_ 2   /* measured: sysroot/abi/macros.facts */

__attribute__((noinline)) int __aixkit_sj_tail(long *env, int save)
{
    env[328/8] = save;
    if (save)
        sigprocmask(SIG_SETMASK_, 0, (sigset_t_ *)&env[336/8]);
    return 0;
}


/* Save registers into env (r3), then branch -- not call -- to
 * __aixkit_sj_tail(env, save), which therefore returns 0 to the setjmp caller.
 * sigsetjmp already has savemask in r4. */
__attribute__((naked, returns_twice)) int setjmp(long *env)
{
    __asm__ volatile(
        "std 1,0(3)\n"
        "std 2,8(3)\n"
        "mflr 0\n"
        "std 0,16(3)\n"
        "mfcr 0\n"
        "std 0,24(3)\n"
        "std 13,32(3)\n"
        "std 14,40(3)\n"
        "std 15,48(3)\n"
        "std 16,56(3)\n"
        "std 17,64(3)\n"
        "std 18,72(3)\n"
        "std 19,80(3)\n"
        "std 20,88(3)\n"
        "std 21,96(3)\n"
        "std 22,104(3)\n"
        "std 23,112(3)\n"
        "std 24,120(3)\n"
        "std 25,128(3)\n"
        "std 26,136(3)\n"
        "std 27,144(3)\n"
        "std 28,152(3)\n"
        "std 29,160(3)\n"
        "std 30,168(3)\n"
        "std 31,176(3)\n"
        "stfd 14,184(3)\n"
        "stfd 15,192(3)\n"
        "stfd 16,200(3)\n"
        "stfd 17,208(3)\n"
        "stfd 18,216(3)\n"
        "stfd 19,224(3)\n"
        "stfd 20,232(3)\n"
        "stfd 21,240(3)\n"
        "stfd 22,248(3)\n"
        "stfd 23,256(3)\n"
        "stfd 24,264(3)\n"
        "stfd 25,272(3)\n"
        "stfd 26,280(3)\n"
        "stfd 27,288(3)\n"
        "stfd 28,296(3)\n"
        "stfd 29,304(3)\n"
        "stfd 30,312(3)\n"
        "stfd 31,320(3)\n"
        "li 4,1\n"
        "b .__aixkit_sj_tail\n");
}

__attribute__((naked, returns_twice)) int _setjmp(long *env)
{
    __asm__ volatile(
        "std 1,0(3)\n"
        "std 2,8(3)\n"
        "mflr 0\n"
        "std 0,16(3)\n"
        "mfcr 0\n"
        "std 0,24(3)\n"
        "std 13,32(3)\n"
        "std 14,40(3)\n"
        "std 15,48(3)\n"
        "std 16,56(3)\n"
        "std 17,64(3)\n"
        "std 18,72(3)\n"
        "std 19,80(3)\n"
        "std 20,88(3)\n"
        "std 21,96(3)\n"
        "std 22,104(3)\n"
        "std 23,112(3)\n"
        "std 24,120(3)\n"
        "std 25,128(3)\n"
        "std 26,136(3)\n"
        "std 27,144(3)\n"
        "std 28,152(3)\n"
        "std 29,160(3)\n"
        "std 30,168(3)\n"
        "std 31,176(3)\n"
        "stfd 14,184(3)\n"
        "stfd 15,192(3)\n"
        "stfd 16,200(3)\n"
        "stfd 17,208(3)\n"
        "stfd 18,216(3)\n"
        "stfd 19,224(3)\n"
        "stfd 20,232(3)\n"
        "stfd 21,240(3)\n"
        "stfd 22,248(3)\n"
        "stfd 23,256(3)\n"
        "stfd 24,264(3)\n"
        "stfd 25,272(3)\n"
        "stfd 26,280(3)\n"
        "stfd 27,288(3)\n"
        "stfd 28,296(3)\n"
        "stfd 29,304(3)\n"
        "stfd 30,312(3)\n"
        "stfd 31,320(3)\n"
        "li 4,0\n"
        "b .__aixkit_sj_tail\n");
}

__attribute__((naked, returns_twice)) int sigsetjmp(long *env, int savemask)
{
    __asm__ volatile(
        "std 1,0(3)\n"
        "std 2,8(3)\n"
        "mflr 0\n"
        "std 0,16(3)\n"
        "mfcr 0\n"
        "std 0,24(3)\n"
        "std 13,32(3)\n"
        "std 14,40(3)\n"
        "std 15,48(3)\n"
        "std 16,56(3)\n"
        "std 17,64(3)\n"
        "std 18,72(3)\n"
        "std 19,80(3)\n"
        "std 20,88(3)\n"
        "std 21,96(3)\n"
        "std 22,104(3)\n"
        "std 23,112(3)\n"
        "std 24,120(3)\n"
        "std 25,128(3)\n"
        "std 26,136(3)\n"
        "std 27,144(3)\n"
        "std 28,152(3)\n"
        "std 29,160(3)\n"
        "std 30,168(3)\n"
        "std 31,176(3)\n"
        "stfd 14,184(3)\n"
        "stfd 15,192(3)\n"
        "stfd 16,200(3)\n"
        "stfd 17,208(3)\n"
        "stfd 18,216(3)\n"
        "stfd 19,224(3)\n"
        "stfd 20,232(3)\n"
        "stfd 21,240(3)\n"
        "stfd 22,248(3)\n"
        "stfd 23,256(3)\n"
        "stfd 24,264(3)\n"
        "stfd 25,272(3)\n"
        "stfd 26,280(3)\n"
        "stfd 27,288(3)\n"
        "stfd 28,296(3)\n"
        "stfd 29,304(3)\n"
        "stfd 30,312(3)\n"
        "stfd 31,320(3)\n"
        "b .__aixkit_sj_tail\n");
}

/* Restore registers from env (r3) and return val (r4, 0 -> 1) at the setjmp site. */
__attribute__((naked, noreturn)) void __aixkit_lj_core(long *env, int val)
{
    __asm__ volatile(
        "ld 13,32(3)\n"
        "ld 14,40(3)\n"
        "ld 15,48(3)\n"
        "ld 16,56(3)\n"
        "ld 17,64(3)\n"
        "ld 18,72(3)\n"
        "ld 19,80(3)\n"
        "ld 20,88(3)\n"
        "ld 21,96(3)\n"
        "ld 22,104(3)\n"
        "ld 23,112(3)\n"
        "ld 24,120(3)\n"
        "ld 25,128(3)\n"
        "ld 26,136(3)\n"
        "ld 27,144(3)\n"
        "ld 28,152(3)\n"
        "ld 29,160(3)\n"
        "ld 30,168(3)\n"
        "ld 31,176(3)\n"
        "lfd 14,184(3)\n"
        "lfd 15,192(3)\n"
        "lfd 16,200(3)\n"
        "lfd 17,208(3)\n"
        "lfd 18,216(3)\n"
        "lfd 19,224(3)\n"
        "lfd 20,232(3)\n"
        "lfd 21,240(3)\n"
        "lfd 22,248(3)\n"
        "lfd 23,256(3)\n"
        "lfd 24,264(3)\n"
        "lfd 25,272(3)\n"
        "lfd 26,280(3)\n"
        "lfd 27,288(3)\n"
        "lfd 28,296(3)\n"
        "lfd 29,304(3)\n"
        "lfd 30,312(3)\n"
        "lfd 31,320(3)\n"
        "ld 0,24(3)\n"
        "mtcrf 0x38,0\n"
        "ld 0,16(3)\n"
        "mtlr 0\n"
        "ld 2,8(3)\n"
        "ld 1,0(3)\n"
        "mr 3,4\n"
        "cmpdi 3,0\n"
        "bnelr\n"
        "li 3,1\n"
        "blr\n"
    );
}

__attribute__((noreturn)) void siglongjmp(long *env, int val)
{
    if (env[328/8])
        sigprocmask(SIG_SETMASK_, (const sigset_t_ *)&env[336/8], 0);
    __aixkit_lj_core(env, val);
}

__attribute__((noreturn)) void longjmp(long *env, int val) { siglongjmp(env, val); }
__attribute__((noreturn)) void _longjmp(long *env, int val) { __aixkit_lj_core(env, val); }
