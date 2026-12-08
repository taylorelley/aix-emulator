/* aixlibc: setjmp/longjmp for IBM-built programs.
 *
 * Programs built by IBM's compilers link small static stubs from AIX's
 * libc.a(longjmp_64.o). Each stub loads the address of libc's data symbol
 * __setjmp into r9 and branches (bctr, keeping the caller's TOC and LR) to a
 * code address stored in it:
 *   __setjmp[0]: common entry, with an operation code in r5 (also copied to
 *                CR6/CR7): setjmp 2, ukey_setjmp 3, sigsetjmp 6, setjmpx 10,
 *                ukey_setjmpx 11, _setjmpx 8, sigsetjmpx 14, _longjmp 16,
 *                longjmp 18, siglongjmp 22, _longjmpx 24, longjmpx 26,
 *                siglongjmpx 30. Bit 0x10 = longjmp; 0x02 = always save or
 *                restore the signal mask; 0x04 = sigsetjmp (save if r4 != 0);
 *                0x08 = "x" variant; 0x01 = ukey variant (r4 = key area).
 *   __setjmp[2]: _setjmp (no operation code).
 * (Interface facts from the stubs' code; private reference.) r3 is the
 * jmp_buf, r4 the value or save-mask argument. The buffer layout is ours:
 * 0 r1, 8 r2, 16 LR, 24 CR, 32 r13-r31, 184 f14-f31, 328 mask-saved flag,
 * 336 signal mask (32 bytes) -- within AIX's 680-byte jmp_buf. Slots 3 and 4
 * hold descriptors of the C helpers that save and restore the mask, so the
 * entry code (running on the caller's TOC) can reach libc's. */
#include <signal.h>

static void sj_save(long *b) { sigprocmask(SIG_SETMASK, 0, (sigset_t *)&b[42]); }
static void sj_restore(long *b) { sigprocmask(SIG_SETMASK, (sigset_t *)&b[42], 0); }

__attribute__((naked)) static void sj_entry(void)
{
    __asm__ volatile(
        "andi. 0,5,0x10\n"
        "bne 0,9f\n"
        /* setjmp: save the caller's state */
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
        "li 6,0\n"
        "andi. 0,5,2\n"
        "beq 0,1f\n"
        "li 6,1\n"
        "1:\n"
        "andi. 0,5,4\n"
        "beq 0,2f\n"
        "cmpdi 0,4,0\n"
        "beq 0,2f\n"
        "li 6,1\n"
        "2:\n"
        "std 6,328(3)\n"
        "cmpdi 0,6,0\n"
        "beq 0,3f\n"
        "mr 31,3\n"
        "stdu 1,-128(1)\n"
        "ld 11,24(9)\n"
        "ld 0,0(11)\n"
        "ld 2,8(11)\n"
        "mtctr 0\n"
        "bctrl\n"
        "addi 1,1,128\n"
        "mr 3,31\n"
        "ld 2,8(3)\n"
        "ld 0,16(3)\n"
        "mtlr 0\n"
        "ld 31,176(3)\n"
        "3:\n"
        "li 3,0\n"
        "blr\n"
        /* longjmp: restore the mask if saved and asked for, then the state */
        "9:\n"
        "mr 31,3\n"
        "mr 30,4\n"
        "andi. 0,5,6\n"
        "beq 0,4f\n"
        "ld 6,328(3)\n"
        "cmpdi 0,6,0\n"
        "beq 0,4f\n"
        "stdu 1,-128(1)\n"
        "ld 11,32(9)\n"
        "ld 0,0(11)\n"
        "ld 2,8(11)\n"
        "mtctr 0\n"
        "bctrl\n"
        "4:\n"
        "mr 3,31\n"
        "mr 4,30\n"
        "ld 1,0(3)\n"
        "ld 2,8(3)\n"
        "ld 0,16(3)\n"
        "mtlr 0\n"
        "ld 0,24(3)\n"
        "mtcr 0\n"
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
        "mr 3,4\n"
        "cmpdi 0,3,0\n"
        "bnelr 0\n"
        "li 3,1\n"
        "blr\n");
}

__attribute__((naked)) static void sj_plain(void)
{
    __asm__ volatile("li 5,0\n"
                     "b .sj_entry\n");
}

long __setjmp[5];

void __aix_setjmp_init(void)
{
	__setjmp[0] = *(long *)(void *)sj_entry;   /* code address from the descriptor */
	__setjmp[2] = *(long *)(void *)sj_plain;
	__setjmp[3] = (long)(void *)sj_save;
	__setjmp[4] = (long)(void *)sj_restore;
}
