/* k32addr.c — VM probe for the 32-bit main-argc gap: a runtime dump of the
 * addresses of the open shr.o's data symbols, used to NAME the garbage value
 * main's argc receives.
 *
 * Measured on AIX 7.2 TL4 SP2 (IBM crt0, our shr.o via LIBPATH): main's argc
 * was -249267544 = 0xF1247AA8, which is exactly this module's data base
 * (0xF1247100, pinned by the dumps below) plus shr.o's __setjmp offset 0x9a8
 * (`powerpc-ibm-aix7.2-nm build/libc32/shr.o` -> `200009a8 D __setjmp`). So
 * the "garbage" is not garbage: it is the address of our __setjmp data
 * symbol, i.e. the value our 32-bit __aix_setjmp_init leaves in r3 / TOC[0]
 * on its way out of start(), which IBM's crt0 then reads as main's argc.
 *
 * Build (VM):     /usr/bin/cc -maix32 -O1 k32addr.c -o k32addr
 * Run   (VM):     LIBPATH=<dir holding the open libc.a> ./k32addr
 * Expected:       each symbol's runtime address; diffing them against a run
 *                 under IBM's shr.o gives the module data base, and
 *                 data_base + <nm offset> names any suspect value.
 *
 * Companion probes: k32px (crt0's saved argc vs main's), k32regs (the
 * register state at main entry). Not part of tests/aixemu/progs/exec32.sh.
 */
#include <stdio.h>
#include <errno.h>

typedef struct { void *obj, *meth, *loc; } objhdl;
extern objhdl __lc_ctype, __lc_charmap;
extern void *__setjmp;

int main(void)
{
	printf("A errno=%p\n", (void *)&errno);
	printf("A lc_ctype=%p lc_charmap=%p\n", (void *)&__lc_ctype, (void *)&__lc_charmap);
	printf("A __setjmp=%p\n", (void *)&__setjmp);
	return 0;
}
