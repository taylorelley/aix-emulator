/* Minimal entry for the aixemu 32-bit XCOFF parse-path unit test: jump to
 * xcoff32_test_main() and exit_group with its return value. Mirrors the loader's
 * start.S entry contract (ELFv1 .opd descriptor; r1 -> initial stack). */
	.section .opd,"aw"
	.align 3
	.globl _start
	.type _start,@function
_start:	.quad .Lxcoff32_start, .TOC.@tocbase, 0
	.text
.Lxcoff32_start:
	mr	3,1
	clrrdi	1,1,4
	li	0,0
	stdu	0,-128(1)
	bl	xcoff32_test_main
	nop
	li	0,234		/* exit_group(r3) */
	sc