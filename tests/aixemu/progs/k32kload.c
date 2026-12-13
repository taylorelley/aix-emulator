/* M5 (32-bit) survey probe: are the kernel load services (kload,
 * kloadquery) resolvable from a 32-bit process?
 *
 * IBM's 32-bit libc.a(shr.o) does NOT import kload/kloadquery (they are in
 * the 64-bit shr_64.o //unix import set), so this measures whether the 32-bit
 * KERNEL still exports them. Addresses are taken, never called: a successful
 * load + run proves resolvability; a loader error proves otherwise. Bounded,
 * deterministic, no hangs.
 *
 * Interface facts measured (AIX 7.2 TL4 SP2 VM, IBM libc):
 *  - Both symbols resolve from a 32-bit program linked with
 *    -bI:k32kload.imp (the program loaded and ran; addresses printed).
 *    The 32-bit kernel exports the load services even though 32-bit IBM
 *    libc never calls them.
 *
 * Build (32-bit, host open toolchain; VM link with IBM ld):
 *   clang --target=powerpc-ibm-aix -O1 -c tests/aixemu/progs/k32kload.c \
 *       --sysroot=build/aixkit/sysroot -o k32kload.o
 *   # VM:  ld k32kload.o /usr/lib/crt0.o -o k32kload -lc \
 *   #         -bI:tests/aixemu/progs/k32kload.imp -blibpath:/usr/lib:/lib
 * Run: ./k32kload (VM). Expected: "k32kload: done" and exit 0.
 * (No 64-bit comparison variant: kload/kloadquery were already probed on
 * the VM by the M2 kload probes.) */
#include <stdio.h>

extern void *kload(void);
extern void *kloadquery(void);

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);
	void *a = (void *)kload;
	void *b = (void *)kloadquery;
	printf("OBS L1 kload@%p kloadquery@%p (addresses only, not called)\n", a, b);
	printf("k32kload: done\n");
	return 0;
}