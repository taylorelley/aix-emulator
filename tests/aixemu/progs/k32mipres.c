/* k32mipres.c — 32-bit __mod_init argument-preservation regression probe.
 *
 * The AIX 32-bit crt0 calls libc's __mod_init descriptor with the process
 * arguments in r3/r4/r5. On real AIX, IBM crt0 + the open shr.o reached main
 * with a corrupted argc (the open init left r3 holding a libc data address),
 * while p_xargc/p_xargv themselves were correct. This probe pins the callee
 * contract directly: call the descriptor with a sentinel in r3 and require
 * that the descriptor call leaves that sentinel in r3.
 *
 * The call is deliberately typed as returning int: the AIX 32-bit ABI puts an
 * integer result in r3, so the C compiler reads the callee's r3 immediately
 * after the descriptor call. (A separate inline `mr r3` after a void call is
 * not reliable: the compiler may insert register reloads before the read.)
 *
 * Build/run (host): see tests/aixemu/progs/exec32.sh's build/run pattern.
 * It is intentionally not added to exec32.sh's fixed check count; the VM
 * IBM-tool proof remains the end-to-end gate.
 */
#include <stdio.h>

extern char __mod_init[];

typedef int (*pres_fn)(int, char **, char **);

#define SENTINEL 0x12345678

int main(void)
{
	pres_fn init = (pres_fn)(void *)__mod_init;
	int r3 = init(SENTINEL, (char **)0, (char **)0);

	printf("k32mipres: r3=%x want=%x\n", (unsigned)r3, SENTINEL);
	if (r3 != SENTINEL)
		return 1;
	puts("k32mipres: done");
	return 0;
}