/* kloader-dl: public-API black box for run-time loading on AIX.
 *
 * Purpose: record how AIX's run-time loading APIs behave, so the next
 * milestone can implement dlopen in aixlibc (replacing the compat.c
 * stubs) and the matching callbacks in aixemu (TODO #3 step 1). Two
 * families, both public APIs only -- a raw loader-table entry (see
 * kloader-block.c) is never called here.
 *
 *  A. dlopen/dlsym/dlclose/dlerror over build/runtime/libgreet.a:
 *     happy path (dlopen RTLD_MEMBER, dlsym, call, dlclose), repeated
 *     dlopen (refcount/handle nature), error paths (nonexistent member,
 *     non-archive file, missing symbol, NULL and bogus handles).
 *  B. load/loadbind/unload over the same archive: load with flags=0,
 *     then a single-bit scan that discovers the L_LOADMEMBER flag value
 *     at run time, then loadbind/unload and their error paths.
 *
 * libgreet.a(shr_64.o) (tests/runtime/build.sh) exports greet() and
 * greet_count and carries a library constructor, so a successful load
 * also proves initialisation ran (greet's output shows init=42).
 *
 * Prototypes:
 *  - dlopen/dlsym/dlclose/dlerror: real <dlfcn.h> from the open sysroot
 *    (RTLD_MEMBER 0x40000, measured; the shlib test uses this pattern).
 *  - load/loadbind/unload: NOT declared by any open header (the sysroot's
 *    <sys/ldr.h> has only loadquery/struct ld_info), so they are
 *    hand-declared here per IBM's public AIX 7.2 Technical Reference
 *    ("load and loadAndInit", "loadbind", "unload" subroutines):
 *        int *load(char *ModuleName, uint Flags, char *LibraryPath)
 *        int loadbind(int Flag, void *ExportPointer, void *ImportPointer)
 *        int unload(int (*FunctionPointer)())
 *    (void* is used for the int* return / function-pointer argument;
 *    pointer size is identical. LibraryPath NULL -> LIBPATH env.)
 *  - UNCERTAINTY: the numeric value of L_LOADMEMBER is not published in
 *    the reachable documentation, so this probe discovers it by loading
 *    "archive(member)" with each single flag bit 0x1..0x40000 in turn
 *    and printing which bit succeeds. The value is a recorded fact.
 *    L_LIBPATH_EXEC/L_NOAUTODEFER are not needed by these checks.
 *  - loadquery: real <sys/ldr.h> (open sysroot); used to observe which
 *    modules are loaded (ldinfo_filename/textorg/dataorg chain) and to
 *    compare against the dlopen handle value (handle nature).
 *
 * Build (aixkit on Linux; no -ldl: dlopen lives in libc.a on AIX):
 *   tests/runtime/build.sh          # first: builds build/runtime/libgreet.a
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/kloader-dl.c \
 *       -o /tmp/kloader-dl
 * Run on the AIX VM (probe and libgreet.a on the VM; run from the
 * directory holding libgreet.a, or pass its path as argv[1]):
 *   timeout 60 /tmp/kloader-dl [path/libgreet.a(shr_64.o)]
 * Run under aixemu (stub state -- the RED for the next milestone;
 * dlopen/dlsym are aixlibc stubs, load/loadbind/unload are not exported
 * so the guarded section prints a skip line; expect FAIL lines and the
 * "not exported by" warnings on stderr):
 *   cd build/runtime && AIXEMU_LIB=../libc timeout 60 \
 *       ../../aixemu/aixemu /tmp/kloader-dl
 *
 * Never hangs: every call is synchronous, every loop bounded (scan: 19
 * bits; module dump: 64 entries). The two calls that could in principle
 * fault on a validating-but-strict loader (unload of a pointer load
 * never returned, dlsym on a bogus handle) run LAST, so all earlier
 * observations survive even if the process dies there.
 */
#include <dlfcn.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/ldr.h>

/* Hand-declared: no open header provides these (see the header comment).
 * Prototypes per IBM AIX 7.2 Technical Reference; taken here as plain
 * function pointers (XCOFF descriptors), like any libc call. */
void *load(const char *ModuleName, unsigned Flags, const char *LibraryPath);
int loadbind(int Flag, void *ExportPointer, void *ImportPointer);
int unload(void *FunctionPointer);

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

/* Dump the loaded-module list via loadquery(L_GETINFO). Returns 1 if any
 * loaded module's name mentions "libgreet". Bounded: 64 chain entries. */
static char qbuf[8192];
static int dump_modules(const char *tag)
{
	/* cleared first: an empty answer writes only the next word, and
	 * a stale name from an earlier dump must not count as a hit */
	memset(qbuf, 0, sizeof qbuf);
	int r = loadquery(L_GETINFO, qbuf, sizeof qbuf);
	int e = errno;
	if (r == -1) {
		obs("loadquery(%s): r=-1 errno=%d", tag, e);
		return 0;
	}
	int found = 0, n = 0;
	for (struct ld_info *lp = (struct ld_info *)qbuf;
	     lp && n < 64; lp = lp->ldinfo_next
			       ? (struct ld_info *)((char *)lp + lp->ldinfo_next)
			       : 0, n++) {
		int m = strstr(lp->ldinfo_filename, "libgreet") != 0;
		found |= m;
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
	/* Default: the archive in the current directory. On the VM run from
	 * the directory holding libgreet.a (or pass the path as argv[1]). */
	const char *path = argc > 1 ? argv[1] : "./libgreet.a(shr_64.o)";

	/* ---- A. dlopen happy path ------------------------------------ */
	/* dlerror() is one-shot (clears on read): always capture it ONCE
	 * into m before printing, never inside the printf argument list. */
	char *m;
	void *h = dlopen(path, RTLD_NOW | RTLD_MEMBER);
	m = dlerror();
	int e = errno;
	ck(h != 0, "dlopen(%s, RTLD_NOW|RTLD_MEMBER): h=%p errno=%d dlerror=%s",
	   path, h, e, m ? m : "(null)");
	if (h) {
		/* Handle nature: is the handle one of the loaded module's
		 * dataorg/textorg values? Dump the list next to it. */
		obs("dlopen handle = %p", h);
		dump_modules("after dlopen");
		void *h2 = dlopen(path, RTLD_NOW | RTLD_MEMBER);
		obs("dlopen again: h2=%p (h=%p, same=%d)", h2, h, h2 == h);
		int (*greetf)(const char *) = (int (*)(const char *))dlsym(h, "greet");
		ck(greetf != 0, "dlsym(h, \"greet\"): %p", (void *)greetf);
		if (greetf) {
			int r = greetf("probe");
			ck(r > 0, "greet(\"probe\"): r=%d (printf chars; init=42 in its output proves the constructor ran)", r);
		}
		void *cnt = dlsym(h, "greet_count");
		obs("dlsym(h, \"greet_count\"): %p (data export; not dereferenced)", cnt);
		void *miss = dlsym(h, "kloader_nosuch_symbol");
		ck(miss == 0, "dlsym(h, missing): %p", miss);
		m = dlerror();
		obs("dlerror after missing symbol: %s", m ? m : "(null)");
		/* Two dlopens above: close twice (refcount behaviour). The
		 * first close must succeed (documented 0); the second is an
		 * observation (docs do not pin down repeat-close). */
		int c1 = dlclose(h);
		m = dlerror();
		ck(c1 == 0, "dlclose(h): r=%d errno=%d dlerror=%s", c1, errno,
		   m ? m : "(null)");
		int c2 = dlclose(h);
		m = dlerror();
		obs("dlclose(h) again: r=%d errno=%d dlerror=%s", c2, errno,
		    m ? m : "(null)");
	}

	/* ---- B. dlopen error paths ----------------------------------- */
	void *hn = dlopen("kloader-no-such-lib.a(shr_64.o)", RTLD_NOW | RTLD_MEMBER);
	ck(hn == 0, "dlopen(nonexistent member): h=%p errno=%d", hn, errno);
	m = dlerror();
	obs("dlerror: %s", m ? m : "(null)");
	m = dlerror();
	obs("dlerror again (one-shot?): %s", m ? m : "(null)");
	/* /tmp is a directory, not an archive: definitely not loadable. */
	void *hd = dlopen("/tmp", RTLD_NOW | RTLD_MEMBER);
	ck(hd == 0, "dlopen(non-archive /tmp): h=%p errno=%d", hd, errno);
	m = dlerror();
	obs("dlerror: %s", m ? m : "(null)");
	/* dlsym with a NULL handle: record, do not assume. */
	void *z = dlsym(0, "greet");
	m = dlerror();
	obs("dlsym(NULL, \"greet\"): %p errno=%d dlerror=%s", z, errno,
	    m ? m : "(null)");

	/* ---- C. load/loadbind/unload (VM only) ------------------------ */
	/* Under aixemu these three are not exported by aixlibc: their
	 * descriptors resolve to 0 (aixemu warns "not exported by") and the
	 * whole section is skipped -- calling them would fault. The
	 * VOLATILE pointers are essential: the compiler assumes a function
	 * address is never null and folds the check away at -O1 otherwise
	 * (verified: the folded version called through the null descriptor
	 * and died with SIGILL under aixemu). */
	void *volatile p_load = (void *)load;
	void *volatile p_lb = (void *)loadbind;
	void *volatile p_un = (void *)unload;
	if (!p_load || !p_lb || !p_un) {
		obs("load/loadbind/unload not provided (load=%p loadbind=%p "
		    "unload=%p): section skipped (stub state)",
		    p_load, p_lb, p_un);
	} else {
		/* Documented: without L_LOADMEMBER the whole "archive(member)"
		 * string is treated as a file name, so this must fail. */
		void *e0 = load(path, 0, 0);
		ck(e0 == 0, "load(%s, flags=0): entry=%p errno=%d "
		   "(documented: fails without L_LOADMEMBER)", path, e0, errno);

		/* Discover the L_LOADMEMBER bit value (uncertainty above):
		 * one load() call per single flag bit, bounded to 19 bits.
		 * Failures leave nothing loaded; stop at the first success. */
		unsigned winner = 0;
		void *entry = 0;
		for (unsigned bit = 1; bit <= 0x40000u; bit <<= 1) {
			void *e = load(path, bit, 0);
			int le = errno;
			printf("obs  load(flags=%#x): entry=%p errno=%d\n", bit, e, le);
			if (e) {
				winner = bit;
				entry = e;
				break;
			}
		}
		ck(winner != 0, "L_LOADMEMBER discovered by scan: %#x", winner);
		if (!winner)
			goto risky; /* no member load possible; skip the rest */

		/* Repeated load of the same module: same entry (refcount)? */
		void *e2 = load(path, winner, 0);
		obs("load again: entry=%p (first=%p, same=%d) errno=%d", e2,
		    entry, e2 == entry, errno);

		/* The module must now appear in the loaded-module list. */
		{
			int seen = dump_modules("after load");
			ck(seen, "loadquery sees libgreet after load");
		}

		/* loadbind against the module itself: Flag is documented
		 * unused; both pointers must be load() return values.
		 * Expected 0 (nothing deferred to resolve). */
		int rb = loadbind(0, entry, entry);
		ck(rb == 0, "loadbind(0, entry, entry): r=%d errno=%d", rb, errno);

		/* unload: documented 0 on success (even if still in use). */
		int ru = unload(entry);
		ck(ru == 0, "unload(entry): r=%d errno=%d", ru, errno);
		dump_modules("after unload");
		obs("(compare: is libgreet still listed?)");

		/* Double unload: docs do not pin this down (0 "even if the
		 * module couldn't be unloaded" vs EINVAL) -- record it. */
		int ru2 = unload(entry);
		obs("unload(entry) again: r=%d errno=%d", ru2, errno);

		/* load of a nonexistent member with the good flag: the
		 * documented ENOENT. */
		void *en = load("kloader-no-such-lib.a(shr_64.o)", winner, 0);
		ck(en == 0, "load(nonexistent member, L_LOADMEMBER): entry=%p errno=%d (documented ENOENT=%d)", en, errno, ENOENT);
	}

	int rg;
	void *bh;
risky:
	/* ---- D. risky calls last (see header comment) ------------------ */
	/* unload of a pointer load never returned: documented EINVAL.
	 * Skipped when unload is not provided (stub state), like section C. */
	if (p_un) {
		rg = unload((void *)0x1234);
		obs("unload(0x1234) (never loaded): r=%d errno=%d (documented EINVAL=%d)",
		    rg, errno, EINVAL);
	} else {
		obs("unload(0x1234) skipped (unload not provided)");
	}
	/* dlsym on a bogus handle: record; a fault here is itself a fact. */
	bh = dlsym((void *)0x1234, "greet");
	m = dlerror();
	obs("dlsym((void*)0x1234, \"greet\"): %p errno=%d dlerror=%s", bh,
	    errno, m ? m : "(null)");

	printf("%s kloader-dl (%d/%d checks)\n", nfail ? "FAIL" : "OK",
	       ncheck - nfail, ncheck);
	return nfail ? 1 : 0;
}
