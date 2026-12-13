/* aixemu: entry point, handoff to an AIX program, kernel-call stub.
 * Linux ppc64 big-endian, ELFv1 (function descriptors in .opd). */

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
