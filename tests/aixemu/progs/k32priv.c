/* k32priv.c — M5 task 6 native discriminator: proves a run under some
 * LIBPATH resolved against the OPEN 32-bit libc.a(shr.o), not IBM's.
 *
 * It imports __aixlibc_* private symbols, which ONLY the open shr.o
 * exports (IBM's shr.o exports none of them -- measured: the open
 * shr.o surface is IBM's 3341 names + 45 private __aixlibc_*). So a
 * program importing them LOADS only when the open shr.o answered.
 *
 * Build (host):   build/aixkit/bin/aix-cc -maix32 -O1 k32priv.c -o k32priv
 *                 (links against the kit sysroot libc.a(shr.o) -- the
 *                  open 32-bit member installed by tools/mkkit.sh)
 * Run   (VM):     LIBPATH=<dir holding the open libc.a> ./k32priv
 *                 -> loads and prints the P lines (GREEN).
 * Control (VM):   same binary with IBM's /usr/lib on the search path
 *                 -> the loader cannot resolve the imports (load
 *                    error 0509) and the program never runs (RED).
 *
 * Under aixemu the same binary runs like any other 32-bit guest
 * (tests/aixemu/progs/exec32.sh); here it is the VM-native proof.
 */
#include <stdio.h>

extern unsigned int __aixlibc_pthread_self(void);
extern int __aixlibc_pthread_equal(unsigned int, unsigned int);

int main(void)
{
	unsigned int self = __aixlibc_pthread_self();

	printf("P1 __aixlibc_pthread_self: %u\n", self);
	printf("P2 __aixlibc_pthread_equal(self,self): %d (want 1)\n",
	       __aixlibc_pthread_equal(self, self));
	puts("k32priv: done");
	return 0;
}
