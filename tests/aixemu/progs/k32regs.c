/* k32regs.c — VM probe for the 32-bit main-argc gap: the caller-saved
 * register state at main's entry, read with inline asm.
 *
 * Purpose: rule out "argc is register-passed to main" and show what our
 * shr.o leaves behind in the registers the AIX entry contract uses. The
 * inline-asm form `mr %0, N` is the one that works here -- clang 19's
 * assembler crashes on a plain `bl` to an external symbol, which is what a
 * direct IBM __mod_init descriptor call would need (the fix-round recipe in
 * docs/HANDOFF.md TODO 6).
 *
 * Measured on AIX 7.2 TL4 SP2 (IBM crt0, our shr.o via LIBPATH): at main
 * entry r14 = 4 (the argc carrier) INTACT in BOTH the good and the bad run;
 * r2/r15/r16 identical across the two libraries. So argc is not
 * register-passed to main, and the corruption happens in crt0's path from
 * its saved state to main's argc parameter, through state our shr.o leaves
 * (r3 = &__setjmp / TOC[0]).
 *
 * Build (VM):     /usr/bin/cc -maix32 -O1 k32regs.c -o k32regs   (IBM crt0)
 * Run   (VM):     LIBPATH=<dir holding the open libc.a> ./k32regs
 * Expected:       the X regs line identical across IBM's and our shr.o while
 *                 the X main argc line differs -- the gap is not in the
 *                 registers at main entry.
 *
 * Not part of tests/aixemu/progs/exec32.sh (needs IBM's crt0).
 */
#include <stdio.h>

int main(int argc, char *argv[], char *envp[])
{
	unsigned long r2, r3, r14, r15, r16;
	__asm__ volatile("mr %0, 2"  : "=r"(r2));
	__asm__ volatile("mr %0, 3"  : "=r"(r3));
	__asm__ volatile("mr %0, 14" : "=r"(r14));
	__asm__ volatile("mr %0, 15" : "=r"(r15));
	__asm__ volatile("mr %0, 16" : "=r"(r16));
	(void)envp;
	printf("X main: argc=%d argv0=%s\n", argc, argv[0]);
	printf("X regs: r2=%lx r3=%lx r14=%lx r15=%lx r16=%lx\n", r2, r3, r14, r15, r16);
	return 0;
}
