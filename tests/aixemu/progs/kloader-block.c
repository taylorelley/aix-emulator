/* kloader-block: read-only introspection of the user-space loader block.
 *
 * Purpose: map how AIX reaches the user-space loader (TODO #3 step 1).
 * libc reads the loader's per-process block as *(&_errno + 16): the errno
 * cell is at exec-context +272 and the block pointer at +288 (see
 * docs/abi/aixemu.md, "Exec context (r18) and kernel data"). This probe
 * walks that block WITHOUT calling anything:
 *   - the block pointer itself,
 *   - the version byte at +21 (documented: 4),
 *   - the &crt0_data slot at +24 (stored by crt0; observation only),
 *   - the callback table at +8: an array of descriptor pointers, one per
 *     loader callback libc can call. Known entries (docs/abi/aixemu.md):
 *       +0   loads a module (used by load/__loadx, e.g. locale modules),
 *       +80  terminates modules (called by exit() via __modfini64, r3 =
 *            the block itself).
 *     The walk prints index, descriptor address and the descriptor's
 *     first two words (entry, TOC) as %#lx, stopping at the first NULL or
 *     after 32 entries (the table under aixemu has exactly 32).
 *
 * READ-ONLY: a table entry is never CALLed here; calling an unknown
 * callback could side-effect the process. kloader-dl.c covers the public
 * APIs (dlopen/load/loadbind/unload) instead.
 *
 * Build:
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/kloader-block.c \
 *       -o /tmp/kloader-block
 * Run on the AIX VM (walks IBM's loader block):
 *   timeout 60 /tmp/kloader-block
 * Run under aixemu (walks OUR block; aixemu/kernel.c implements it):
 *   AIXEMU_LIB=build/libc timeout 60 aixemu/aixemu /tmp/kloader-block
 * Expected on both: "OK kloader-block (...)" and exit 0.
 *
 * Observations to record after the VM run (facts, not docs):
 *  - the block pointer value and its neighbourhood (is it a heap/static
 *    address? same process-wide for all threads?),
 *  - the version byte on IBM's block (documented 4; aixemu uses 4),
 *  - whether &crt0_data at +24 is non-zero (crt0-stored) on AIX,
 *  - the table length on AIX: where the first NULL falls, and whether
 *    entry +80 (terminate modules) is present as documented.
 */
#include <errno.h> /* errno is (*_Errno()): the errno cell libc reads */
#include <stdarg.h>
#include <stdio.h>

static int ncheck, nfail;

static void ck(int ok, const char *fmt, ...)
{
	va_list ap;
	ncheck++;
	if (!ok)
		nfail++;
	fputs(ok ? "OK " : "FAIL ", stdout);
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	putchar('\n');
}

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);

	/* The block, exactly as libc reaches it: *(&_errno + 16). */
	char *blk = *(char **)((char *)&errno + 16);
	ck(blk != 0, "block: *(&errno+16) = %p", (void *)blk);
	if (!blk)
		goto done;

	/* +21: block version (documented 4; aixemu/kernel.c stores 4). */
	int ver = *(unsigned char *)(blk + 21);
	ck(ver == 4, "block+21: version byte = %d (documented: 4)", ver);

	/* +24: &crt0_data, stored by crt0 (observation only; no expectation:
	 * whether crt0 filled it is itself a fact to record). */
	unsigned long crt0 = *(unsigned long *)(blk + 24);
	printf("obs  block+24: &crt0_data slot = %#lx\n", crt0);

	/* +8: table of descriptor pointers for the loader callbacks. */
	unsigned long *table = *(unsigned long **)(blk + 8);
	ck(table != 0, "block+8: callback table = %#lx", table);
	if (!table)
		goto done;

	for (int i = 0; i < 32; i++) {
		unsigned long d = table[i];
		if (!d) {
			printf("obs  table[%d] (+%d): NULL (end of table)\n", i, i * 8);
			break;
		}
		unsigned long *e = (unsigned long *)d;
		const char *mark =
		    i == 0 ? "   <- +0: loads a module (load/__loadx)"
		    : i == 10 ? "   <- +80: terminates modules (exit/__modfini64)"
		    : "";
		printf("obs  table[%2d] (+%-3d): d=%#lx entry=%#lx toc=%#lx%s\n",
		       i, i * 8, d, e[0], e[1], mark);
	}

done:
	printf("%s kloader-block (%d/%d checks)\n", nfail ? "FAIL" : "OK",
	       ncheck - nfail, ncheck);
	return nfail ? 1 : 0;
}