/* k32px.c — VM probe for the 32-bit main-argc gap (M5 task 6 native proof):
 * separates "crt0 lost the arguments" from "crt0 lost them on the way to
 * main". It reads the argc/argv the loader handed crt0 (p_xargc/p_xargv, the
 * IBM crt0's saved copies) next to the argc/argv main itself received.
 *
 * Measured on AIX 7.2 TL4 SP2 (IBM's /usr/bin/cc-built binary, our open
 * libc.a(shr.o) via LIBPATH):
 *     p_xargc = 4 (correct), p_xargv correct, main's argc = -249267544
 * So the arguments ARRIVE intact and are corrupted between crt0's saved state
 * and main's argc parameter -- the corruption is in our 32-bit
 * __mod_init/start exit state (r3 = &__setjmp, our module's TOC[0]), which
 * IBM's crt0 reads on the way to main. IBM crt0 + IBM shr.o and our crt0 +
 * our shr.o are both correct; only the MIX is wrong.
 *
 * Build (VM):     /usr/bin/cc -maix32 -O1 k32px.c -o k32px   (IBM crt0)
 * Run   (VM):     LIBPATH=<dir holding the open libc.a> ./k32px
 * Expected:       p_xargc/argv correct, main argc correct once the exit-state
 *                 gap is fixed; wrong main argc while it is not.
 *
 * It also builds and links against OUR crt0 (sysroot/crt/crt0_32.c defines
 * p_xargc/p_xargv the same way), where the values agree -- that is the "our
 * crt0 + our shr.o is correct" side of the measurement. The GAP itself needs
 * IBM's crt0, so this probe is not wired into
 * tests/aixemu/progs/exec32.sh; companions k32regs/k32addr are the same.
 */
#include <stdio.h>

extern int p_xargc;
extern char **p_xargv;

int main(int argc, char *argv[])
{
	printf("P main argc=%d argv0=%s\n", argc, argv[0]);
	printf("P &p_xargc=%p p_xargc=%d\n", (void *)&p_xargc, p_xargc);
	printf("P &p_xargv=%p p_xargv=%p (main argv=%p)\n",
	       (void *)&p_xargv, (void *)p_xargv, (void *)argv);
	return 0;
}
