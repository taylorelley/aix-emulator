/* aixemu: entry point, handoff to an AIX program, kernel-call stub.
 * 64-bit: Linux ppc64 big-endian, ELFv1 (function descriptors in .opd).
 * 32-bit: Linux ppc32 big-endian, System V (plain functions, no .opd). The
 *         AIX guest uses 32-bit function descriptors {fn, toc, env}; the
 *         stubs below bridge the guest's descriptor calls to the loader's
 *         plain C code (kernel.c is built -fno-pic, so it needs no TOC). */

#ifdef __powerpc64__
	.section .opd,"aw"
	.align 3
	.globl _start
	.type _start,@function
_start:	.quad .L._start, .TOC.@tocbase, 0

	.globl aixemu_enter
	.type aixemu_enter,@function
aixemu_enter:
	.quad .L.aixemu_enter, .TOC.@tocbase, 0

	.text
/* Linux entry: r1 -> argc, argv..., 0, envp..., 0, auxv */
.L._start:
	mr	3,1
	clrrdi	1,1,4
	li	0,0
	stdu	0,-128(1)
	bl	aixemu_main
	nop
	li	0,234		/* exit_group(r3) */
	sc

/* aixemu_enter(entry_desc, argc, argv, envp, ctx, init_desc): start an AIX
 * program at __start with the register contract of AIX exec (see
 * docs/abi/crt0-64.md): r14 argc, r15 argv, r16 envp, r18 context, r19
 * initialisation routine. __start does not return (it calls exit). */
.L.aixemu_enter:
	mr	14,4
	mr	15,5
	mr	16,6
	mr	18,7
	mr	19,8
	ld	0,0(3)
	ld	2,8(3)
	mtctr	0
	li	3,0
	li	4,0
	li	5,0
	bctrl
	li	0,234
	sc

/* aixemu_call_desc(desc): call an AIX function descriptor (AIX/ELFv1:
 * {entry, TOC, env}) with no arguments -- the loader's module init/fini
 * entries (docs/abi/aixemu.md). The host TOC and LR are saved in the new
 * frame and restored on return (bctrl overwrites LR; the guest returns the
 * LR it found, so it must not be the return address); the descriptor's TOC
 * is loaded for the call, as for any cross-module call. */
	.globl aixemu_call_desc
	.section .opd,"aw"
	.align 3
aixemu_call_desc:
	.quad .L.aixemu_call_desc, .TOC.@tocbase, 0
	.text
.L.aixemu_call_desc:
	mr	11,3		/* descriptor */
	stdu	1,-112(1)		/* frame */
	mflr	0
	std	0,88(1)		/* save LR */
	std	2,80(1)		/* save host TOC */
	ld	0,0(11)		/* entry */
	ld	2,8(11)		/* descriptor TOC */
	mtctr	0
	bctrl
	ld	0,88(1)		/* restore LR */
	mtlr	0
	ld	2,80(1)		/* restore host TOC */
	addi	1,1,112
	blr

/* Kernel-call stub: every /unix function import is bound to a descriptor
 * {aixemu_kstub_code, &stubinfo[i], 0}; the caller loads r2 from it, so on
 * entry r2 -> {index, loader TOC}. The index goes to aixemu_kcall as its
 * 9th argument (in the parameter save area of a new frame), so concurrent
 * threads do not share state. The AIX caller restores its own TOC from
 * 40(r1) after the call, as for any cross-module call. */
	.globl aixemu_kstub_code
aixemu_kstub_code:
	ld	11,0(2)
	ld	2,8(2)
	mflr	0
	std	0,16(1)
	stdu	1,-128(1)
	std	11,112(1)
	bl	aixemu_kcall
	nop
	addi	1,1,128
	ld	0,16(1)
	mtlr	0
	blr

/* aixemu_clone(flags, stack, ctx, ptid): Linux clone; the child starts with
 * the registers of an AIX struct tstate context (gpr 0-31 at 0, iar 264,
 * lr 272, ctr 280, cr 288) on the given stack. Returns the child's tid (or
 * -errno) in the parent. */
	.globl aixemu_clone
	.section .opd,"aw"
	.align 3
aixemu_clone:
	.quad .L.aixemu_clone, .TOC.@tocbase, 0
	.text
.L.aixemu_clone:
	std	5,-8(4)		/* ctx, found by the child below its stack */
	mr	5,6		/* parent_tidptr */
	li	6,0
	li	7,0
	li	0,120		/* clone */
	sc
	bns+	1f
	neg	3,3
1:	cmpdi	3,0
	bnelr
	ld	3,-8(1)
	ld	0,264(3)
	mtctr	0
	ld	0,272(3)
	mtlr	0
	lwz	0,288(3)
	mtcr	0
	ld	0,0(3)
	ld	1,8(3)
	ld	2,16(3)
	ld	4,32(3)
	ld	5,40(3)
	ld	6,48(3)
	ld	7,56(3)
	ld	8,64(3)
	ld	9,72(3)
	ld	10,80(3)
	ld	11,88(3)
	ld	12,96(3)
	ld	13,104(3)
	ld	14,112(3)
	ld	15,120(3)
	ld	16,128(3)
	ld	17,136(3)
	ld	18,144(3)
	ld	19,152(3)
	ld	20,160(3)
	ld	21,168(3)
	ld	22,176(3)
	ld	23,184(3)
	ld	24,192(3)
	ld	25,200(3)
	ld	26,208(3)
	ld	27,216(3)
	ld	28,224(3)
	ld	29,232(3)
	ld	30,240(3)
	ld	31,248(3)
	ld	3,24(3)
	bctr

#else /* !__powerpc64__ -- Linux ppc32 (System V), run under qemu-ppc (aixemu32).
 *
 * The loader's own code is plain ppc32 (-fno-pic: absolute addressing, no
 * TOC). The AIX guest uses 32-bit function descriptors {fn, toc, env}; the
 * stubs below bridge the guest's descriptor calls to the loader's C code.
 * Measured facts: the guest __start descriptor (docs/abi, crt0_32) takes
 * argc/argv/envp in r3/r4/r5; a ppc32 stack argument sits at 8(r1) at the
 * call; the 32-bit kernel millicode addresses are in kernel.c. */

	.text
/* Linux entry: r1 -> argc, argv..., 0, envp..., 0, auxv (32-bit words). */
	.globl _start
_start:
	mr	3,1		/* r3 = stack pointer (aixemu_main's sp) */
	rlwinm	1,1,0,0,27	/* align sp to 16 */
	li	0,0
	stwu	0,-48(1)	/* scratch frame */
	bl	aixemu_main
	nop
	li	0,234		/* exit_group(r3) */
	sc

/* aixemu_enter(desc, argc, argv, envp, ctx, init): start a 32-bit AIX
 * program at its __start function descriptor {fn, toc, env}. ctx/init are
 * unused at 32-bit (the 32-bit crt0 makes no loader-context store).
 * __start does not return (it calls exit). */
	.globl aixemu_enter
aixemu_enter:
	lwz	0,0(3)		/* r0 = desc->fn (code) */
	lwz	2,4(3)		/* r2 = desc->toc */
	mr	3,4		/* r3 = argc */
	mr	4,5		/* r4 = argv */
	mr	5,6		/* r5 = envp */
	mtctr	0
	bctrl			/* call desc->fn with r2 = toc */
	li	0,234		/* (unreachable: __start calls exit) */
	sc

/* aixemu_call_desc(desc): call a 32-bit guest function descriptor
 * {fn, toc, env} with no arguments (the __rtinit init/fini entries,
 * kernel.c rtinit_run). desc arrives as a u64 in r3:r4; guest addresses
 * fit in r4. LR and the host TOC are saved across the call, as in the
 * 64-bit form above. */
	.globl aixemu_call_desc
aixemu_call_desc:
	mr	11,4		/* r4 = low word of desc (guest address) */
	mflr	0
	stwu	1,-32(1)
	stw	0,24(1)		/* save LR */
	stw	2,28(1)		/* save host TOC */
	lwz	0,0(11)		/* entry */
	lwz	2,4(11)		/* descriptor TOC */
	mtctr	0
	bctrl
	lwz	0,24(1)
	mtlr	0
	lwz	2,28(1)
	addi	1,1,32
	blr

/* Kernel-call stub: every /unix function import is bound to a descriptor
 * {aixemu_kstub_code, &sinfo[i], 0}; the guest's descriptor call sets
 * r2 = &sinfo[i] and branches here. sinfo = {idx, toc}; idx is passed to
 * aixemu_kcall as its 9th argument -- the ppc32 stack-argument slot at 8(r1)
 * -- so concurrent threads do not share state. The loader is -fno-pic, so
 * aixemu_kcall needs no TOC; the guest restores its own r2 after the call. */
	.globl aixemu_kstub_code
aixemu_kstub_code:
	mflr	0
	stwu	1,-32(1)	/* frame */
	stw	0,24(1)		/* save LR at 24(r1) (clear of the arg slot) */
	lwz	0,0(2)		/* r0 = sinfo->idx */
	stw	0,8(1)		/* 9th argument: idx at 8(r1) */
	bl	aixemu_kcall
	nop
	lwz	0,24(1)		/* reload LR */
	addi	1,1,32
	mtlr	0
	blr

/* aixemu_clone(flags, stack, ctx, ptid): 32-bit thread creation. The 32-bit
 * AIX tstate/register-context layout is NOT measured (the kit has no 32-bit
 * libpthreads, and the M5 gate programs are single-threaded), so this is
 * deliberately deferred: it fails cleanly (-1) rather than restoring a
 * context from an unknown layout. The 64-bit clone above uses the measured
 * struct __context64. A 32-bit pthreads gate must measure the layout first. */
	.globl aixemu_clone
aixemu_clone:
	li	3,-1
	blr

#endif /* __powerpc64__ */
