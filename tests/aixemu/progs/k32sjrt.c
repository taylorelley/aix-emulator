/* k32sjrt.c — 32-bit AIX __setjmp/__longjmp round-trip probe.
 *
 * Calls the __setjmp common entry with operation 0 (_setjmp) and operation 2
 * (setjmp), then, on each first return, calls it again with operation 18
 * (longjmp, value 42). Each longjmp must return to its first call's return
 * point with r3 == 42 and the saved GPR state intact. Operation 2 also
 * exercises the saved-signal-mask helper path.
 *
 * The asm-goto form keeps the call and the post-call register read in one
 * asm statement, so the longjmp resumes at the instruction that copies r3
 * into the C variable (a separate `mr r3` after a void call is not reliable).
 *
 * Build/run (host): see tests/aixemu/progs/exec32.sh's build/run pattern.
 */
#include <stdio.h>

extern long __setjmp[];

#define CLOBBERS \
	"memory", "ctr", "lr", "cc", \
	"r0", "r3", "r4", "r5", "r6", "r7", "r8", "r9", "r10", "r11", "r12"

static int roundtrip(int *buf, long *base, int op)
{
	int rc;

	__asm__ goto(
		"mr 9,%[base]\n"
		"mr 3,%[buf]\n"
		"mr 5,%[op]\n"
		"lwz 6,0(%[base])\n"
		"mtctr 6\n"
		"bctrl\n"
		"mr %[rc],3\n"
		: [rc] "=&r"(rc)
		: [base] "r"(base), [buf] "r"(buf), [op] "r"(op)
		: CLOBBERS
		: resumed);
resumed:
	if (rc == 0) {
		/* This does not return normally: it jumps back into the first
		 * asm statement above, at the `mr %[rc],3` instruction. */
		__asm__ volatile(
			"mr 9,%[base]\n"
			"mr 3,%[buf]\n"
			"li 4,42\n"
			"li 5,18\n"
			"lwz 6,0(%[base])\n"
			"mtctr 6\n"
			"bctrl\n"
			:
			: [base] "r"(base), [buf] "r"(buf)
			: CLOBBERS);
	}
	return rc;
}

int main(void)
{
	int buf1[64], buf2[64];
	int rc;

	rc = roundtrip(buf1, __setjmp, 0);
	printf("k32sjrt: op0 rc=%d\n", rc);
	if (rc != 42)
		return 1;
	rc = roundtrip(buf2, __setjmp, 2);
	printf("k32sjrt: op2 rc=%d\n", rc);
	if (rc != 42)
		return 1;
	puts("k32sjrt: done");
	return 0;
}