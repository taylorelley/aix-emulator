/* M5 (32-bit) survey probe: the /unix kernel-call import mechanism from a
 * 32-bit program -- kread imported with the syscall3264 keyword.
 *
 * Runs UNCHANGED as 32-bit or 64-bit; the two runs on the same AIX VM are
 * the comparison (M5 survey, areas 2/4). Bounded, deterministic, no hangs:
 * kread(-1, buf, 0) is the benign EBADF shape.
 *
 * Interface facts measured (AIX 7.2 TL4 SP2 VM, IBM libc):
 *  - A 32-bit program can import a /unix kernel FUNCTION with the same
 *    "syscall3264" keyword the 64-bit libc/unix.imp uses; IBM ld links it
 *    and the loader resolves it. kread(-1,buf,0) returned -1 with errno 9
 *    (EBADF) -- the 32-bit kernel-call path works like the 64-bit one at
 *    the import/class level.
 *  - Corroborating static facts: libc.a(shr.o) (32-bit) exports 558 SV3264
 *    kernel-function symbols (class 18, ifile //unix) and 16 UA data symbols
 *    -- the same counts the 64-bit shr_64.o has for SV3264 (558). (Measured
 *    with tools/xcoffdump.py on the VM-fetched archives.)
 *  - IBM ld warns "Duplicate symbol: kread" (shr.o imports it too); harmless.
 *
 * Build (32-bit, host open toolchain; VM link with IBM ld):
 *   clang --target=powerpc-ibm-aix -O1 -c tests/aixemu/progs/k32kcall.c \
 *       --sysroot=build/aixkit/sysroot -o k32kcall.o
 *   # VM:  ld k32kcall.o /usr/lib/crt0.o -o k32kcall -lc \
 *   #         -bI:tests/aixemu/progs/k32kcall.imp -blibpath:/usr/lib:/lib
 * Build (64-bit comparison, kit):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/k32kcall.c \
 *       -Wl,-bI:tests/aixemu/progs/k32kcall.imp -o k32kcall64
 * Run: ./k32kcall (VM). Expected: "k32kcall: done" and exit 0. */
#include <stdio.h>
#include <errno.h>

extern long kread(int, void *, long);

int main(void)
{
	char buf[16];
	setvbuf(stdout, 0, _IONBF, 0);
	errno = 0;
	long r = kread(-1, buf, 0);
	printf("OBS K1 kread(-1,buf,0) = %ld errno=%d\n", r, errno);
	printf("k32kcall: done\n");
	return 0;
}