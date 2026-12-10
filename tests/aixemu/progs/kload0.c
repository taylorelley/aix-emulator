/* M4 fact-gathering, Area 4: the user-space loader block, as libc sees it
 * (docs/abi/aixemu.md: ctx+288, read by libc as *(&_errno + 16)), and what
 * dlopen does with it. Run three ways and compare:
 *   1. VM, IBM libc native:      ./kload0            (the real loader block)
 *   2. aixemu, IBM libc:         AIXEMU_LIB=private/vm-ref:build/runtime \
 *                                    aixemu/aixemu /tmp/kload0
 *   3. aixemu, our libc:         AIXEMU_LIB=build/libc aixemu/aixemu /tmp/kload0
 *
 * The shlib runtime test under aixemu with IBM libc showed dlopen failing
 * with ENOSYS ("Function not implemented") WITHOUT any /unix kernel call in
 * the trace -- IBM libc short-circuits before calling the loader. This probe
 * dumps the guest-visible block state (words, callback table, version byte)
 * so the two IBM-libc streams can be compared and the short-circuit located.
 *
 * Phases (bounded and deterministic):
 *   B0/B1  the block pointer and its words (nonzero only), version byte.
 *   B2     the callback table at +8: each descriptor's entry word. On real
 *          AIX the table holds 15 valid entries (M2 kloader-block finding)
 *          and the tail is garbage -- each deref is wrapped in
 *          sigsetjmp/siglongjmp so the walk reports the faulting index
 *          instead of dying (the M2 containment pattern).
 *   B3     dlopen of a nonexistent path (clean failure everywhere: ENOENT
 *          on real AIX per the kloader-dl probe; ENOSYS under aixemu with
 *          IBM libc).
 *   B4     gating experiment: zero each of the block words +0/+32/+56/+64
 *          in turn (real AIX: nonzero there, zero under aixemu), dlopen
 *          again, restore. If zeroing a field turns the VM's ENOENT into
 *          the ENOSYS seen under aixemu, that field gates dlopen. The
 *          writes are per-process and restored; the callback table (+8)
 *          and the version bytes are never touched, so the exit path is
 *          unaffected.
 *   B5     the internal load entry IBM libc exports (__loadx, SV in
 *          shr_64.o.exports), called with (nonexistent path, 0): does it
 *          also short-circuit, or does it reach a loader callback? A crash
 *          here is itself an observation (process-local, nothing lost).
 *
 * Build and run (host):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/kload0.c -o /tmp/kload0
 * Expected: "kload0: done" and exit 0 (observation probe). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <setjmp.h>
#include <dlfcn.h>
#include <unistd.h>

static volatile int faulted;
static sigjmp_buf jump_env;

static void on_fault(int sig)
{
	(void)sig;
	faulted = 1;
	siglongjmp(jump_env, 1);
}

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);
	printf("kload0: M4 area-4 probe (pid %ld)\n", (long)getpid());

	/* The loader block: libc reads it as *(&_errno + 16) (aixemu.md). */
	void **block = (void **)((char *)&errno + 16);
	printf("OBS B0 &errno=%p block-slot-value=%p\n", (void *)&errno,
	       (void *)*block);
	if (!block || !*block) {
		printf("FAIL no loader block at *(&_errno + 16)\n");
		return 1;
	}
	unsigned long *b = (unsigned long *)*block;

	/* B1: block words 0..15 (128 bytes), nonzero only. */
	printf("OBS B1 block words (offset: value), nonzero only:\n");
	for (int i = 0; i < 16; i++)
		if (b[i])
			printf("OBS B1   +%d (0x%x): %lx\n", 8 * i, 8 * i, b[i]);
	printf("OBS B1   version byte +21 = %d; bytes +20..+23 = %02x %02x %02x %02x\n",
	       ((unsigned char *)b)[21], ((unsigned char *)b)[20], ((unsigned char *)b)[21],
	       ((unsigned char *)b)[22], ((unsigned char *)b)[23]);
	printf("OBS B1   +24 (crt0_data slot) = %p\n", (void *)b[3]);

	/* B2: the callback table at +8, contained against a garbage tail. */
	void **table = (void **)b[1];
	if (!table) {
		printf("FAIL no callback table at block+8\n");
		return 1;
	}
	printf("OBS B2 callback table at %p; entries (index: descriptor -> entry):\n",
	       (void *)table);
	{
		/* The containment is for the B2 walk only: the old handlers come
		 * back afterwards, so a fault in B3..B5 is not mistaken for a
		 * table-tail fault (and B4's restore is never skipped). */
		struct sigaction sa, old_segv, old_ill, old_bus;
		memset(&sa, 0, sizeof sa);
		sa.sa_handler = on_fault;
		int r = sigaction(SIGSEGV, &sa, &old_segv);
		printf("OBS B2 containment: sigaction(SIGSEGV) r=%d errno=%d "
		       "(0 = contained walk; nonzero = walk uncontained, may fault)\n", r, errno);
		sa.sa_handler = on_fault;
		sigaction(SIGILL, &sa, &old_ill);
		sa.sa_handler = on_fault;
		sigaction(SIGBUS, &sa, &old_bus);
		for (int i = 0; i < 32; i++) {
			faulted = 0;
			if (sigsetjmp(jump_env, 1) == 0) {
				void *desc = table[i];
				unsigned long entry = desc ? *(unsigned long *)desc : 0;
				printf("OBS B2   +%-3d (cb+%d): desc=%p entry=%lx\n",
				       8 + 8 * i, 8 * i, desc, entry);
			} else {
				printf("OBS B2   +%-3d (cb+%d): DEREF FAULTED -- table ends here\n",
				       8 + 8 * i, 8 * i);
				break;
			}
		}
		if (r == 0)
			sigaction(SIGSEGV, &old_segv, 0);
		sigaction(SIGILL, &old_ill, 0);
		sigaction(SIGBUS, &old_bus, 0);
	}

	/* B3: dlopen of a nonexistent path. */
	errno = 0;
	void *h = dlopen("/nonexistent-kload0-lib.a(shr_64.o)", RTLD_NOW);
	char *e = dlerror();
	printf("OBS B3 dlopen(nonexistent) = %p errno=%d dlerror=[%s]\n", h, errno,
	       e ? e : "(null)");
	if (h)
		dlclose(h);

	/* B4: gating experiment -- zero each candidate word, dlopen, restore. */
	{
		static const int offs[] = {0, 32, 56, 64};
		for (size_t i = 0; i < sizeof offs / sizeof offs[0]; i++) {
			unsigned long save = b[offs[i] / 8];
			b[offs[i] / 8] = 0;
			errno = 0;
			h = dlopen("/nonexistent-kload0-lib.a(shr_64.o)", RTLD_NOW);
			e = dlerror();
			printf("OBS B4 zero +%-2d (was %lx): dlopen = %p errno=%d dlerror=[%s]\n",
			       offs[i], save, h, errno, e ? e : "(null)");
			if (h)
				dlclose(h);
			b[offs[i] / 8] = save;
		}
	}

	/* B5: the internal load entry (__loadx), nonexistent path. */
	{
		long (*loadx)(const char *, long);
		loadx = (long (*)(const char *, long))dlsym(RTLD_DEFAULT, "__loadx");
		if (!loadx) {
			printf("OBS B5 __loadx not found via dlsym errno=%d\n", errno);
		} else {
			errno = 0;
			long r = loadx("/nonexistent-kload0-lib.a(shr_64.o)", 0);
			printf("OBS B5 __loadx(nonexistent, 0) = %ld errno=%d\n", r, errno);
		}
	}

	printf("kload0: done\n");
	return 0;
}
