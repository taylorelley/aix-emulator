/* kload: black-box contract probe for the KERNEL-side load services.
 *
 * Purpose: TODO #3 step 1 asks how IBM's libc reaches the system loader for
 * load/loadbind/unload/dlopen. Round 1 (kloader-dl.c) pinned the PUBLIC API
 * contract; this probe goes one level down and asks whether /unix's exported
 * `kload` / `kloadquery` (libc/unix.imp lines 243-244) are the services the
 * user-space loader is built on. The answer decides M2's route: if kload is
 * usable, libc's load()/dlopen() can be a thin wrapper; if not, M2 implements
 * them without it.
 *
 * Interface facts used:
 *  - `kload` and `kloadquery` are imported from /unix by name through an
 *    import file (kload.imp, storage class syscall3264 = SV3264, the class
 *    libc/unix.imp uses for them). The program activates on real AIX with
 *    both, which is itself the first fact: both names are in the kernel's
 *    export list.
 *  - Signatures are NOT published. The probe assumes the register convention
 *    every other /unix call uses (arguments r3, r4, r5...; result r3; 0 or -1
 *    plus the thread errno on failure) and then varies the argument shapes to
 *    find which slot means what.
 *  - Public contracts from round 1: load(name, L_LOADMEMBER=0x100, NULL)
 *    returns the module's data base and fails with ENOENT without the member
 *    bit; loadquery(L_GETINFO=2, buf, len) fills an ld_info chain. <sys/ldr.h>
 *    (open sysroot) supplies the L_* command values.
 *
 * ORDERING -- a successful kload is DESTRUCTIVE, so the probe is shaped
 * around that (measured, see the report):
 *   - kloadquery is read-only and leaves the process intact: section A.
 *   - every kload call that FAILS leaves nothing loaded: section B.
 *   - load() first, then ONE kload(), then the cross-checks: section C/D/E.
 *     This is the one ordering measured to survive (load, loadquery, kload,
 *     loadquery, load again -- all clean).
 *   - a SECOND kload, the ignored-third-argument variants, the whole-archive
 *     form and the read through kload's return value were not known to be
 *     safe beforehand, so they form the tail (section F) and run after every
 *     check above.
 * A successful kload does NOT register the module with the user-space loader
 * and makes the following public load() fail (ENOMEM) or crash loadquery's
 * chain walk (SIGSEGV) -- recorded in the report, and the reason section F
 * exists at all.
 *
 * NEVER dereferences a small integer: the (flags, path) swap shape is
 * deliberately NOT tried. Passing 0x100 in r3 would make the kernel chase
 * address 0x100 if r3 were the path. The slot order is instead established
 * from two calls that keep a VALID POINTER in every pointer slot (B4/B5): a
 * pointer used as `flags` is only ever read as an integer, never chased.
 *
 * Build:
 *   tests/runtime/build.sh          # first: builds build/runtime/libgreet.a
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/kload.c \
 *       -Wl,-bI:tests/aixemu/progs/kload.imp -o /tmp/kload
 * Run on the AIX VM (probe and libgreet.a in the same directory):
 *   /tmp/kload
 * Under aixemu (the stub state, for contrast -- measured): kload and
 * kloadquery are unimplemented kernel calls there, so every call returns -1
 * with ENOSYS (109) and sections A/B report FAIL; load/loadquery are not
 * exported by aixlibc, so sections C and E are skipped through the null
 * descriptor guard. The probe still runs to its verdict instead of dying.
 * Expected on AIX: "OK kload (...)" and exit 0.
 *
 * Observations to record after the VM run (facts, not docs):
 *  - which kloadquery commands /unix accepts, what each writes back, and
 *    whether the length argument is honoured,
 *  - whether kload's slots are (path, flags) like the public load(),
 *  - whether kload's success value is the module data base,
 *  - whether a kload-loaded module shows up in loadquery's module list,
 *  - whether errno is cleared on success.
 */
#include <errno.h>
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/ldr.h>
#include <unistd.h>

/* Kernel calls imported from /unix (kload.imp). The signatures are the ones
 * this probe is testing, not published facts; the third argument is passed so
 * r5 is always defined (F2 shows it is ignored). k_load1 is the SAME kernel
 * call declared with one argument -- r4/r5 are then whatever the caller
 * leaves behind, which is the "kload(path)" shape the brief asks about. */
long k_load(const char *, unsigned, const char *) __asm__("kload");
long k_load1(const char *) __asm__("kload");
long k_query(int, void *, unsigned) __asm__("kloadquery");

/* Public APIs, for the cross-checks (round 1 established these). Under
 * aixlibc they are not exported yet, so their descriptors resolve to 0 and
 * calling them faults: the probe takes them through VOLATILE pointers and
 * skips the sections that need them (the kloader-dl.c pattern -- at -O1 the
 * compiler otherwise folds a null-function check away). */
void *load(const char *, unsigned, const char *);
int loadquery(int, void *, unsigned);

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

/* The thread's errno cell, reached directly: errno is (*_Errno()) and
 * _Errno() is __attribute__((const)), so the macro alone can be cached across
 * a kernel call. Preset to a distinctive value, it answers "did this call
 * touch errno?". */
static int *errno_cell(void) { return _Errno(); }

/* --- F: contained read ---------------------------------------------- */
static sigjmp_buf segjb;
static volatile int segarmed;

static void onsegv(int s, siginfo_t *si, void *uc)
{
	(void)s; (void)si; (void)uc;
	if (segarmed)
		siglongjmp(segjb, 1);
	_exit(9); /* not expected: the handler is armed only inside peek() */
}

/* Read one word through p and report whether the address is mapped. One
 * load, recovered by SIGSEGV.
 *
 * sigsetjmp saves the signal mask and the handler runs with SA_NODEFER:
 * siglongjmp leaves the handler without the mask restoration a normal return
 * performs, so a blocked SIGSEGV would make the next fault re-execute its
 * instruction forever (see kloader-block.c for the observed hang). */
static int peek(void *p, unsigned long *out)
{
	segarmed = 1;
	if (sigsetjmp(segjb, 1) == 0) {
		*out = *(volatile unsigned long *)p;
		segarmed = 0;
		return 1;
	}
	segarmed = 0;
	return 0;
}

/* --- module list ---------------------------------------------------- */
/* Separate buffer: kloadquery and loadquery(L_GETINFO) want different sizes
 * (kloadquery refuses a buffer that is too small with ENOMEM). */
static char qbuf[65536];
static char lbuf[16384];

/* Dump the loaded-module list. Returns how many entries name libgreet, so a
 * second registration shows up as a count change. Bounded: 32 entries.
 * Returns -1 when loadquery is not callable (stub state). */
static int dump_modules(const char *tag, void *volatile p_lq)
{
	if (!p_lq) {
		obs("loadquery not provided: module list skipped (%s)", tag);
		return -1;
	}
	int (*lq)(int, void *, unsigned) = (int (*)(int, void *, unsigned))p_lq;
	int r = lq(L_GETINFO, lbuf, sizeof lbuf);
	int e = errno;
	if (r == -1) {
		obs("loadquery(%s): r=-1 errno=%d", tag, e);
		return -1;
	}
	int found = 0, n = 0;
	for (struct ld_info *lp = (struct ld_info *)lbuf;
	     lp && n < 32;
	     lp = lp->ldinfo_next ? (struct ld_info *)((char *)lp + lp->ldinfo_next) : 0,
	     n++) {
		int m = strstr(lp->ldinfo_filename, "libgreet") != 0;
		found += m;
		printf("obs  module[%d]%s: %s textorg=%#lx dataorg=%#lx\n", n,
		       m ? " *" : "", lp->ldinfo_filename,
		       (unsigned long)lp->ldinfo_textorg,
		       (unsigned long)lp->ldinfo_dataorg);
	}
	return found;
}

int main(int argc, char **argv)
{
	setvbuf(stdout, 0, _IONBF, 0);
	const char *path = argc > 1 ? argv[1] : "./libgreet.a(shr_64.o)";
	const char *bad = "./kload-no-such-lib.a(shr_64.o)";
	int *ep = errno_cell();
	int i;

	/* ---- A. kloadquery: which commands does /unix accept? ---------- */
	/* Read-only: a valid buffer, no module side effect, and measured to
	 * leave the process intact (a later public load() still succeeds). */
	obs("A. kloadquery command scan (sys/ldr.h: 1=GETMESSAGES 2=GETINFO "
	    "3=GETLIBPATH 8=GETXINFO)");
	for (i = 0; i <= 20; i++) {
		memset(qbuf, 0, sizeof qbuf);
		*ep = 4242;
		long r = k_query(i, qbuf, sizeof qbuf);
		/* %.20s stops after 20 bytes even with no NUL, so this is safe
		 * for commands that write binary data. */
		printf("obs  kloadquery(%2d, buf, %u) = %ld errno=%d w0=%#lx "
		       "s=\"%.20s\"\n", i, (unsigned)sizeof qbuf, r, *ep,
		       *(unsigned long *)qbuf, (char *)qbuf);
	}
	/* Is the length argument honoured? Both of these are measured to be
	 * refused with ENOMEM when the buffer is too small for the answer. */
	*ep = 4242;
	long rl = k_query(3, qbuf, 8);
	obs("kloadquery(3, buf, 8) = %ld errno=%d (short buffer)", rl, *ep);
	*ep = 4242;
	rl = k_query(5, qbuf, 1024);
	obs("kloadquery(5, buf, 1024) = %ld errno=%d (short buffer)", rl, *ep);
	*ep = 4242;
	rl = k_query(3, qbuf, 0);
	obs("kloadquery(3, buf, 0) = %ld errno=%d", rl, *ep);

	/* ---- B. kload: slots and failure conventions -------------------- */
	obs("B. kload failure shapes (nothing loaded yet)");
	*ep = 4242;
	long r0 = k_load(0, 0, 0);
	ck(r0 == 0, "kload(NULL, 0, NULL) = %ld errno=%d", r0, *ep);
	*ep = 4242;
	long r1 = k_load(0, 0x100, 0);
	obs("kload(NULL, 0x100, NULL) = %ld errno=%d", r1, *ep);
	*ep = 4242;
	long r2 = k_load("", 0x100, 0);
	obs("kload(\"\", 0x100, NULL) = %ld errno=%d", r2, *ep);
	/* flags = 0 with the REAL module: round 1 recorded that the public
	 * load() fails this way without the member bit. Safe -- it fails. */
	*ep = 4242;
	long rz = k_load(path, 0, 0);
	ck(rz == 0, "kload(module, flags=0, NULL) = %ld errno=%d "
	   "(documented: fails without the member bit)", rz, *ep);
	/* The one-argument shape: r4/r5 undefined. Pointed at a NONEXISTENT
	 * module on purpose -- with r4 undefined the call could just as
	 * easily succeed and load the real module, which is destructive. */
	*ep = 4242;
	long r1a = k_load1(bad);
	obs("kload(nonexistent) [one argument, r4/r5 undefined] = %ld errno=%d",
	    r1a, *ep);
	*ep = 4242;
	long rn = k_load("kload-no-such-lib.a", 0x100, 0);
	obs("kload(nonexistent, NO \"(member)\" syntax) = %ld errno=%d", rn, *ep);
	*ep = 4242;
	long r3 = k_load(bad, 0x100, 0);
	ck(r3 == 0 && *ep == ENOENT,
	   "kload(nonexistent member, 0x100) = %ld errno=%d (ENOENT=%d)", r3, *ep,
	   ENOENT);

	/* Slot-order discriminators, both pointer-safe (see the header):
	 *  B4: r3 = the real module, r4 = a pointer read as a flag word. If r4
	 *      is the flags slot the kernel reads an integer and rejects the
	 *      unknown bits; if the slots were swapped, r4 (a path) would be
	 *      chased as an address.
	 *  B5: r3 = a nonexistent module, r4 = the real module. r3-is-the-path
	 *      must give ENOENT; swapped slots would succeed. */
	*ep = 4242;
	long r4 = k_load(path, (unsigned)(unsigned long)bad, 0);
	obs("kload(module, ptr-as-flags) = %ld errno=%d (a flag word, not a "
	    "chased address: no fault)", r4, *ep);
	*ep = 4242;
	long r5 = k_load(bad, (unsigned)(unsigned long)path, 0);
	ck(r5 == 0 && *ep == ENOENT,
	   "kload(nonexistent, module-as-flags) = %ld errno=%d "
	   "(ENOENT => r3 is the path, r4 the flags)", r5, *ep);

	/* Which single flag bit is the member-load bit? Scan the low bits only:
	 * every one of these fails, so nothing gets loaded and the process
	 * stays clean. 0x100 (the public L_LOADMEMBER) is tried in section D
	 * instead, where its one destructive success can be controlled. */
	obs("B2. kload single-bit scan over the low flag bits (all must fail)");
	unsigned lowok = 0;
	for (unsigned bit = 1; bit <= 0x80u; bit <<= 1) {
		*ep = 4242;
		long v = k_load(path, bit, 0);
		printf("obs  kload(module, %#x) = %ld errno=%d\n", bit, v, *ep);
		if (v)
			lowok |= bit;
	}
	ck(lowok == 0, "no flag bit <= %#x loads the module (scan found %#x)",
	   0x80u, lowok);

	/* ---- C. the public contract, first (measured safe) -------------- */
	/* Under aixlibc load/loadquery are not exported yet: their descriptors
	 * are 0 and calling them faults (measured: SIGILL at pc 0). Take them
	 * through VOLATILE pointers and skip what needs them. */
	void *volatile p_load = (void *)load;
	void *volatile p_lq = (void *)loadquery;
	int have_public = p_load != 0 && p_lq != 0;
	if (!have_public)
		obs("load/loadquery not exported (load=%p loadquery=%p): "
		    "sections C and E skipped; D still runs its kload half",
		    p_load, p_lq);
	void *entry = 0;
	long v = 0;
	int after_load = -1;
	if (have_public) {
		obs("C. public load() baseline");
		*ep = 4242;
		entry = ((void *(*)(const char *, unsigned, const char *))p_load)(
		    path, 0x100, 0);
		ck(entry != 0, "load(%s, 0x100, NULL) = %p errno=%d", path,
		   entry, *ep);
		after_load = dump_modules("after public load", p_lq);
		ck(after_load == 1, "loadquery lists libgreet exactly once "
		   "after public load (found %d)", after_load);
	}

	/* ---- D. ONE kload against the same module ---------------------- */
	obs("D. kload(module, 0x100, NULL) -- the one destructive call");
	*ep = 4242;
	v = k_load(path, 0x100, 0);
	/* Captured NOW: later calls overwrite errno, and section F's read
	 * through v needs to know whether this call succeeded. */
	int v_ok = v != 0 && *ep == 4242;
	ck(v != 0 && v != -1, "kload succeeded: %#lx", v);   /* -1: ENOSYS etc. */
	obs("kload value = %#lx (public load's data base = %p)", v, entry);
	if (have_public)
		ck((unsigned long)entry != (unsigned long)v,
		   "kload's value is NOT the module data base (load=%p "
		   "kload=%#lx)", entry, v);
	/* errno on success: it was preset to 4242. Round 1 recorded the same
	 * "not cleared" behaviour for the public load(). */
	ck(*ep == 4242, "errno after a successful kload = %d (preset 4242: %s)",
	   *ep, *ep == 4242 ? "unchanged" : "overwritten");
	int after_kload = dump_modules("after kload", p_lq);
	if (have_public)
		ck(after_kload == after_load,
		   "libgreet entries in loadquery: %d after public load, %d "
		   "after kload -- kload registers nothing with the user-space "
		   "loader", after_load, after_kload);

	/* ---- E. the public loader still works afterwards --------------- */
	if (have_public) {
		obs("E. public load() again after the kload");
		*ep = 4242;
		void *entry2 = ((void *(*)(const char *, unsigned, const char *))p_load)(
		    path, 0x100, 0);
		obs("public load again = %p (first %p, same=%d) errno=%d",
		    entry2, entry, entry2 == entry, *ep);
	}

	/* ---- F. tail: never measured safe, so last --------------------- */
	obs("F. tail (unproven-safe calls, after every check above)");
	*ep = 4242;
	long v2 = k_load(path, 0x100, 0);
	obs("kload again = %#lx (first %#lx, same=%d) errno=%d -- idempotence?",
	    v2, v, v2 == v, *ep);
	*ep = 4242;
	long v3 = k_load(path, 0x100, "/usr/lib");
	obs("kload(module, 0x100, \"/usr/lib\") = %#lx (same=%d)", v3, v3 == v);
	*ep = 4242;
	long v4 = k_load(path, 0x100, path);
	obs("kload(module, 0x100, module) = %#lx (same=%d) -- is the third "
	    "argument ignored?", v4, v4 == v);
	/* The archive with NO "(member)" syntax: does kload accept a whole
	 * archive the way load() does not? Destructive if it loads, so it is
	 * here, after every check. */
	*ep = 4242;
	long va = k_load("./libgreet.a", 0x100, 0);
	obs("kload(\"./libgreet.a\", 0x100, NULL) [no member syntax] = %#lx "
	    "errno=%d", va, *ep);
	{
		/* Only worth reading through a value a SUCCESSFUL kload
		 * returned (v_ok, captured at the call). Guarded so the probe
		 * still reaches its verdict under aixemu, where kload returns
		 * -1 (ENOSYS) and the emulator reports a guest SIGSEGV instead
		 * of delivering a recoverable one (same gap kloader-block.c
		 * records). */
		if (v_ok) {
			struct sigaction sa;
			sigemptyset(&sa.sa_mask);
			sa.sa_flags = SA_SIGINFO | SA_NODEFER;
			sa.sa_sigaction = onsegv;
			sigaction(SIGSEGV, &sa, 0);
			unsigned long w = 0;
			int ok = peek((void *)(unsigned long)v, &w);
			ck(ok, "read through kload's value %#lx: %s", v,
			   ok ? "mapped" : "SIGSEGV -- not a user address");
			if (ok)
				obs("word at %#lx = %#lx", v, w);
		} else {
			obs("read through kload's value skipped: the call did "
			    "not succeed here (v=%#lx errno=%d)", v, *ep);
		}
	}

	printf("%s kload (%d/%d checks)\n", nfail ? "FAIL" : "OK",
	       ncheck - nfail, ncheck);
	return nfail ? 1 : 0;
}
