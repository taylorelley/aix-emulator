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

/* Kernel-call stub: every /unix function import is bound to a descriptor
 * {aixemu_kstub_code, &stubinfo[i], 0}; the caller loads r2 from it, so on
 * entry r2 -> {index, loader TOC}. Record the index and tail-call the C
 * dispatcher, which returns straight to the AIX caller (which restores its
 * own TOC from 40(r1), as for any cross-module call). */
	.globl aixemu_kstub_code
aixemu_kstub_code:
	ld	11,0(2)
	ld	2,8(2)
	addis	12,2,kcall_idx@toc@ha
	std	11,kcall_idx@toc@l(12)
	b	aixemu_kcall
	nop
