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
 *     first two words (entry, TOC) as %#lx.
 *
 * CONTAINMENT (this is the fix over the first round): the first walk died
 * with SIGSEGV (RC=139) on a garbage entry past the valid region, after
 * mapping 15 entries (+0..+112). Every dereference below now runs inside a
 * sigsetjmp/siglongjmp recovery window armed by a SIGSEGV handler, so a
 * faulting entry is RECORDED and the walk CONTINUES: the report says how far
 * the valid entries extend, where the first faulting entry is, and what the
 * fault pattern looks like all the way to the end of the table.
 *
 * READ-ONLY: a table entry is never CALLed here; calling an unknown
 * callback could side-effect the process. kloader-dl.c covers the public
 * APIs (dlopen/load/loadbind/unload) instead.
 *
 * Build:
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/kloader-block.c \
 *       -o /tmp/kloader-block
 * Run on the AIX VM (walks IBM's loader block):
 *   /tmp/kloader-block
 * Expected on the VM: "OK kloader-block (...)" and exit 0, with the walk
 * surviving every faulting entry.
 *
 * Under aixemu (measured): the walk reads aixemu's 32-entry table and then
 * the EMULATOR reports "signal 11" and stops -- aixemu does not hand the
 * guest a SIGSEGV it can recover from, so the containment cannot engage
 * there. That is an aixemu gap, not a defect of this probe; the VM is the
 * oracle for the table's extent. (sigsetjmp/siglongjmp themselves do work
 * under aixemu: the program's setjmp stubs dispatch through libc's
 * __setjmp, which aixlibc exports.)
 *
 * Observations to record after the VM run (facts, not docs):
 *  - the block pointer value and its neighbourhood (is it a heap/static
 *    address? same process-wide for all threads?),
 *  - the version byte on IBM's block (documented 4; aixemu uses 4),
 *  - whether &crt0_data at +24 is non-zero (crt0-stored) on AIX,
 *  - the table length on AIX: where the first fault falls, how many entries
 *    are valid, and whether entry +80 (terminate modules) is present.
 */
#include <errno.h> /* errno is (*_Errno()): the errno cell libc reads */
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <unistd.h>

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

static void obs(const char *fmt, ...)
{
	va_list ap;
	fputs("obs  ", stdout);
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	putchar('\n');
}

/* --- SIGSEGV containment -------------------------------------------- */
static sigjmp_buf segjb;
static volatile int segarmed; /* 1 only inside a recovery window */
static volatile int segword;  /* index of the word that faulted */
static int nseg;              /* faults contained so far */

static void onsegv(int s, siginfo_t *si, void *uc)
{
	(void)s; (void)si; (void)uc;
	if (segarmed) {
		nseg++;
		siglongjmp(segjb, 1);
	}
	/* A fault outside a window: nothing to recover to. write(2) is the
	 * async-safe way to say so, then die with a distinct code. */
	static const char msg[] = "kloader-block: SIGSEGV outside a recovery "
				  "window\n";
	(void)!write(2, msg, sizeof msg - 1);
	_exit(90);
}

/* Read up to n consecutive words from p. Returns n on success, or the index
 * of the word that faulted (0..n-1) -- segword holds it either way.
 *
 * sigsetjmp's second argument is 1 (save the signal mask) AND the handler is
 * installed with SA_NODEFER. Both are needed, and the reason is a hang that
 * cost a VM run to find: siglongjmp leaves the handler by jumping, so the
 * mask restoration that a normal handler return performs never happens. With
 * SIGSEGV left blocked, the very next fault re-executes its instruction for
 * ever (observed: the process pinned a core at 120% CPU instead of dying).
 * Saving and restoring the mask -- and never blocking SIGSEGV in the first
 * place -- keeps recovery repeatable, which this walk needs (it contains
 * every faulting entry, not just the first). */
static int safe_read(void *p, unsigned long *out, int n)
{
	segword = 0;
	segarmed = 1;
	if (sigsetjmp(segjb, 1) == 0) {
		const volatile unsigned char *q = (const volatile unsigned char *)p;
		for (segword = 0; segword < n; segword++)
			out[segword] =
			    *(const volatile unsigned long *)(q + segword * 8);
		segarmed = 0;
		return n;
	}
	segarmed = 0;
	return segword;
}

static void arm_handler(void)
{
	struct sigaction sa;
	sigemptyset(&sa.sa_mask);
	sa.sa_flags = SA_SIGINFO | SA_NODEFER;
	sa.sa_sigaction = onsegv;
	sigaction(SIGSEGV, &sa, 0);
}

#define MAXENTRIES 64

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);
	arm_handler();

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
	unsigned long crt0 = 0;
	if (safe_read(blk + 24, &crt0, 1) == 1)
		printf("obs  block+24: &crt0_data slot = %#lx\n", crt0);
	else
		printf("obs  block+24: unreadable (fault at word %d)\n", segword);

	/* +8: table of descriptor pointers for the loader callbacks. */
	unsigned long tablev = 0;
	ck(safe_read((void *)(blk + 8), &tablev, 1) == 1 && tablev != 0,
	   "block+8: callback table = %#lx", tablev);
	if (!tablev)
		goto done;
	unsigned long *table = (unsigned long *)tablev;

	/* The walk. Reading table[i] and dereferencing it are TWO separate
	 * windows: a short table faults on the read, a garbage descriptor
	 * faults on the dereference, and the two are reported differently. */
	int valid = 0, firstfault = -1, ended = 0;
	for (int i = 0; i < MAXENTRIES; i++) {
		unsigned long w[2] = { 0, 0 };
		unsigned long d = 0;

		if (safe_read(&table[i], &d, 1) != 1) {
			printf("obs  table[%2d] (+%-3d): table itself faulted "
			       "(word %d) -- end of the table array\n",
			       i, i * 8, segword);
			ended = 1;
			break;
		}
		if (!d) {
			printf("obs  table[%2d] (+%-3d): NULL (end of table)\n",
			       i, i * 8);
			ended = 1;
			break;
		}
		if (safe_read((void *)d, w, 2) != 2) {
			if (firstfault < 0)
				firstfault = i;
			printf("obs  table[%2d] (+%-3d): d=%#lx FAULT "
			       "(dereference word %d)\n",
			       i, i * 8, d, segword);
			continue;
		}
		valid++;
		const char *mark =
		    i == 0 ? "   <- +0: loads a module (load/__loadx)"
		    : i == 10 ? "   <- +80: terminates modules (exit/__modfini64)"
		    : "";
		printf("obs  table[%2d] (+%-3d): d=%#lx entry=%#lx toc=%#lx%s\n",
		       i, i * 8, d, w[0], w[1], mark);
	}
	if (!ended)
		obs("walk reached the %d-entry bound without finding the end "
		    "of the table", MAXENTRIES);

	/* firstfault is the start of the garbage tail: everything before it is
	 * a readable descriptor, everything after it is memory that merely
	 * happens to be mapped (see the report -- past the table the words
	 * read back look like PowerPC instruction codes, not pointers). */
	char fbuf[32];
	if (firstfault < 0)
		snprintf(fbuf, sizeof fbuf, "none");
	else
		snprintf(fbuf, sizeof fbuf, "%d (+%d)", firstfault, firstfault * 8);
	obs("walk: %d contiguous valid entries (+0..+%d), first faulting "
	    "entry = %s, %d further entries readable but past the table, "
	    "%d faults contained", firstfault < 0 ? MAXENTRIES : firstfault,
	    (firstfault < 0 ? MAXENTRIES : firstfault) * 8 - 8, fbuf,
	    valid - (firstfault < 0 ? MAXENTRIES : firstfault), nseg);
	ck(valid > 0, "the table holds at least one readable descriptor "
	   "(%d valid)", valid);
	ck(firstfault > 0, "the walk ran into the end of the valid region "
	   "(first faulting entry = %s)", fbuf);
	ck(ended, "the walk found where the table ends (NULL entry, short "
	   "table, or the %d-entry bound)", MAXENTRIES);

done:
	printf("%s kloader-block (%d/%d checks)\n", nfail ? "FAIL" : "OK",
	       ncheck - nfail, ncheck);
	return nfail ? 1 : 0;
}
