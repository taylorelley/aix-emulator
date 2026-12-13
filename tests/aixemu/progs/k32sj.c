/* k32sj.c — 32-bit AIX __setjmp stub-path probe.
 *
 * IBM-built 32-bit programs reach libc's setjmp implementation through the
 * __setjmp table: the static stub loads &__setjmp into r9 and branches to
 * __setjmp[0] with the operation code in r5. This probe calls that entry
 * directly with the plain setjmp operation (2), which is the path IBM's cat
 * exercises before reading a file.
 *
 * Build/run (host): see tests/aixemu/progs/exec32.sh's build/run pattern.
 */
#include <stdio.h>

extern long __setjmp[];

int main(void)
{
	int buf[64];
	register int *b asm("r30") = buf;
	register long *base asm("r29") = __setjmp;
	int rc;

	__asm__ volatile(
		"mr 9,%1\n"
		"mr 3,%2\n"
		"li 5,2\n"
		"lwz 6,0(%1)\n"
		"mtctr 6\n"
		"bctrl\n"
		"mr %0,3\n"
		: "=&r"(rc)
		: "r"(base), "r"(b)
		: "memory", "ctr", "lr", "cc", "r0", "r5", "r6", "r9");

	printf("k32sj: rc=%d\n", rc);
	if (rc != 0)
		return 1;
	puts("k32sj: done");
	return 0;
}