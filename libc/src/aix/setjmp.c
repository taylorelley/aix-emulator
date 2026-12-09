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

static void sj_save(long *b)
{
#if defined(__64BIT__)
	sigprocmask(SIG_SETMASK, 0, (sigset_t *)&b[42]);
#else
	/* 32-bit layout below: saved-mask flag at word 23, sigset_t (8 bytes)
	 * at word 24. The 64-bit layout (flag word 41, mask word 42) is kept
	 * verbatim in the 64-bit branch. */
	sigprocmask(SIG_SETMASK, 0, (sigset_t *)&b[24]);
#endif
}
static void sj_restore(long *b)
{
#if defined(__64BIT__)
	sigprocmask(SIG_SETMASK, (sigset_t *)&b[42], 0);
#else
	sigprocmask(SIG_SETMASK, (sigset_t *)&b[24], 0);
#endif
}

#if defined(__64BIT__)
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
#else
/* 32-bit AIX setjmp stub. The 64-bit implementation above saves 64-bit GPRs
 * and f14-f31 into a 680-byte buffer; the measured 32-bit jmp_buf is 64 ints
 * (256 bytes), so this path saves the 32-bit GPR state and the 8-byte AIX
 * sigset_t only. Layout: r1@0, r2@4, LR@8, CR@12, r13-r31@16..88,
 * saved-mask flag@92, sigset_t@96. r9 holds &__setjmp; slots 3 and 4 are the
 * sj_save/sj_restore function descriptors (bytes 12 and 16). */
__attribute__((naked)) static void sj_entry(void)
{
    __asm__ volatile(
        "andi. 0,5,0x10\n"
        "bne 0,9f\n"
        /* setjmp: save the caller's state */
        "stw 1,0(3)\n"
        "stw 2,4(3)\n"
        "mflr 0\n"
        "stw 0,8(3)\n"
        "mfcr 0\n"
        "stw 0,12(3)\n"
        "stw 13,16(3)\n"
        "stw 14,20(3)\n"
        "stw 15,24(3)\n"
        "stw 16,28(3)\n"
        "stw 17,32(3)\n"
        "stw 18,36(3)\n"
        "stw 19,40(3)\n"
        "stw 20,44(3)\n"
        "stw 21,48(3)\n"
        "stw 22,52(3)\n"
        "stw 23,56(3)\n"
        "stw 24,60(3)\n"
        "stw 25,64(3)\n"
        "stw 26,68(3)\n"
        "stw 27,72(3)\n"
        "stw 28,76(3)\n"
        "stw 29,80(3)\n"
        "stw 30,84(3)\n"
        "stw 31,88(3)\n"
        "li 6,0\n"
        "andi. 0,5,2\n"
        "beq 0,1f\n"
        "li 6,1\n"
        "1:\n"
        "andi. 0,5,4\n"
        "beq 0,2f\n"
        "cmpwi 0,4,0\n"
        "beq 0,2f\n"
        "li 6,1\n"
        "2:\n"
        "stw 6,92(3)\n"
        "cmpwi 0,6,0\n"
        "beq 0,3f\n"
        "mr 31,3\n"
        "stwu 1,-16(1)\n"
        /* r10 is caller-saved: the descriptor address must not clobber the
         * callee-saved r30 that the stub is saving/restoring for its caller. */
        "lwz 10,12(9)\n"
        "lwz 0,0(10)\n"
        "lwz 2,4(10)\n"
        "lwz 11,8(10)\n"
        "mtctr 0\n"
        "bctrl\n"
        "addi 1,1,16\n"
        "mr 3,31\n"
        "lwz 2,4(3)\n"
        "lwz 0,8(3)\n"
        "mtlr 0\n"
        "lwz 31,88(3)\n"
        "3:\n"
        "li 3,0\n"
        "blr\n"
        /* longjmp: restore the mask if saved and asked for, then the state */
        "9:\n"
        "mr 31,3\n"
        "mr 30,4\n"
        "andi. 0,5,6\n"
        "beq 0,4f\n"
        "lwz 6,92(3)\n"
        "cmpwi 0,6,0\n"
        "beq 0,4f\n"
        "stwu 1,-16(1)\n"
        "lwz 10,16(9)\n"
        "lwz 0,0(10)\n"
        "lwz 2,4(10)\n"
        "lwz 11,8(10)\n"
        "mtctr 0\n"
        "bctrl\n"
        "addi 1,1,16\n"
        "4:\n"
        "mr 3,31\n"
        "mr 4,30\n"
        "lwz 1,0(3)\n"
        "lwz 2,4(3)\n"
        "lwz 0,8(3)\n"
        "mtlr 0\n"
        "lwz 0,12(3)\n"
        "mtcr 0\n"
        "lwz 13,16(3)\n"
        "lwz 14,20(3)\n"
        "lwz 15,24(3)\n"
        "lwz 16,28(3)\n"
        "lwz 17,32(3)\n"
        "lwz 18,36(3)\n"
        "lwz 19,40(3)\n"
        "lwz 20,44(3)\n"
        "lwz 21,48(3)\n"
        "lwz 22,52(3)\n"
        "lwz 23,56(3)\n"
        "lwz 24,60(3)\n"
        "lwz 25,64(3)\n"
        "lwz 26,68(3)\n"
        "lwz 27,72(3)\n"
        "lwz 28,76(3)\n"
        "lwz 29,80(3)\n"
        "lwz 30,84(3)\n"
        "lwz 31,88(3)\n"
        "mr 3,4\n"
        "cmpwi 0,3,0\n"
        "beq 0,5f\n"
        "blr\n"
        "5:\n"
        "li 3,1\n"
        "blr\n");
}
#endif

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
