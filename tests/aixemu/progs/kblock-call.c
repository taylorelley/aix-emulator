/* kblock-call: identify loader-block callback entries by controlled calls.
 *
 * Purpose: round 2 mapped the per-process loader block (*(&errno + 16)) and
 * its callback table at block+8: 15 contiguous function descriptors
 * (+0..+112, one TOC), +0 documented as "loads a module" and index 10 (+80)
 * as "terminates modules" (called by exit). Round 2's P3 showed the
 * descriptors never change across load/dlopen/dlclose, so identification
 * needs CALLS into the entries. This probe makes them -- black box, no
 * disassembly, no IBM source: one candidate call shape per entry per process
 * invocation, every call wrapped in the proven sigsetjmp(buf,1)/SA_NODEFER
 * containment (kloader-block.c / kload.c), and a FRESH PROCESS per
 * (entry, shape) pair because a wrong call can crash or contaminate the
 * loader state.
 *
 * Method: the public contracts round 1 measured (kloader-dl.c, 13/13) are
 * the oracle. Each shape calls ONE block entry with the arguments the
 * corresponding public service takes, then observes return value, errno
 * (preset to 4242 so "was it touched?" is answerable), the loadquery module
 * list before/after, and -- where the contract allows -- constructor side
 * effects through the loaded module. Identification = observable effect
 * matching the public contract:
 *
 *   load(path, L_LOADMEMBER=0x100, NULL)  -> module data base, registers
 *   dlopen(path, RTLD_NOW|RTLD_MEMBER)    -> small-int handle, runs
 *                                            constructors, registers
 *   dlsym(handle, "greet")                 -> callable symbol address
 *   dlclose(handle)                        -> 0
 *   loadquery(L_GETINFO=2, buf, len)       -> ld_info chain
 *   unload(entry)                          -> 0 (list unchanged)
 *   loadbind(0, entry, entry)              -> 0
 *
 * Shapes (argv[2]):
 *   0 loadquery-like  entry(cmd, buf, len), cmds 1..8   (read-only)
 *   1 loadbind-like   public load setup, then entry(0, entry, entry)
 *   2 dlsym-like      public dlopen setup, then entry(handle, "greet")
 *   3 dlclose-like    public dlopen setup, then entry(handle, 0, 0)
 *   4 unload-like     public load setup,  then entry(entry, 0, 0)
 *   5 load-like       entry(path, 0x100, 0)             (mutating)
 *   6 dlopen-like     entry(path, RTLD_NOW|RTLD_MEMBER, 0) (mutating)
 *   7 verify0         entry 0 only: re-verify the documented +0=load contract
 *  Index 10 (+80, terminate-modules) is NEVER called: its contract is known
 *  and it is destructive by design. The probe refuses it; the runner skips it.
 *
 * Diagnostic shapes (added while discovering the calling convention; all
 * contained and bounded, they are the evidence tool for the findings below):
 *   8 selftest        NO entry calls: proves the descriptor-call machinery
 *                     (public load through call_desc, dlsym, symbol call)
 *                     and calibrates the public loadbind's NULL-pointer
 *                     behaviour (it returns EINVAL; it does not fault)
 *   9 memdiag         contained reads/writes around desc/TOC: module-region
 *                     permission map, block field dump, r2 discriminators
 *  10 r2sweep         sweep r2 over the block region, load shape per value
 *  11 blockconv       provision pages below the block (mmap), then call
 * argv[3] = "blockr2": call the entry with r2 = the per-process block
 *  instead of the descriptor's TOC word (synthetic {fn, block} descriptor).
 *
 * CALLING-CONVENTION FINDINGS (VM, 2026-12-09; the reason shapes 8-11 exist):
 *  - The entries are NOT callable by the naive descriptor call (r2 = the
 *    descriptor's TOC word): the whole loader-module region is mapped
 *    READ-ONLY, and the entry prologues write to r2+0x400 (proven: with
 *    r2=0 the fault moves to 0x400; with r2=toc it faults on the read-only
 *    page at toc+0x400). Most entries fault there under every shape.
 *  - With r2 = the per-process block (writable), the prologue write succeeds
 *    and entry +0 validates r3 as a path (bogus path -> 0/ENOENT, the
 *    documented load failure mode) -- but the full load path then needs
 *    per-process state below the block (block-0xaa0, unmapped; mmap
 *    provisioning is refused), faults, and DAMAGES the loader state
 *    (the public loadquery afterwards walks a garbage chain).
 *  - No r2 anchor completes a real load/dlopen through a block entry.
 *    Matching IBM's entry identities is not achievable by black-box calls;
 *    see the report for the per-entry matrix and the M2 conclusions.
 *
 * Ordering: the runner tries, per entry, the read-only shape 0 first, then
 * the mutating shapes 5/6, then the setup-based 1/2, and the destructive
 * 4/3 last. Each (entry, shape) pair is a separate process invocation.
 *
 * Verdicts (one VERDICT line per run, the run's product):
 *   IDENTIFIED-as-<service>  observable effect matches the public contract
 *   NO-MATCH                 the call completed; effects do not match
 *   FAULT                    the candidate call faulted (contained)
 *   CONTAMINATED             the candidate returned but the public loadquery
 *                            afterwards fails or faults (state damaged)
 *   SETUP-FAULT / SETUP-SKIP the public setup call failed / is unavailable
 *   BAD-DESC                 the table slot is not a readable descriptor
 *   SKIPPED                  index 10 (terminate-modules), by design
 * Exit codes: 0 = a verdict was printed and every check passed; 1 = a
 * verdict was printed but at least one check failed (nfail > 0); 2 =
 * usage error; 90 = a fault outside a recovery window (should not
 * happen); 92 = the 10s self-alarm fired (hang guard -- a misread
 * entry must not be able to wedge the sweep).
 *
 * No /unix imports are needed (no imp file): everything goes through the
 * block table and the public APIs.
 *
 * Build:
 *   build/aixkit/bin/aix-cc -O1 -Wall tests/aixemu/progs/kblock-call.c \
 *       -o /tmp/kblock-call
 * Run on the AIX VM (probe and libgreet.a in the same directory):
 *   /tmp/kblock-call <entry 0..14, skip 10> <shape 0..11>
 * e.g. /tmp/kblock-call 0 5   (the documented +0=load entry, load shape)
 *      /tmp/kblock-call 0 7   (verify0: re-verify +0=load)
 *
 * Observations to record after the VM runs (facts, not docs):
 *  - for each entry: which shape(s) reproduce a public contract, and the
 *    observed return/errno/list effects that support the identification;
 *  - whether entry +0 reproduces the documented load contract (shape 7);
 *  - which entries match no public shape (internal loader helpers);
 *  - whether any entry's shape call damages loader state (CONTAMINATED).
 */
#include <dlfcn.h>
#include <errno.h>
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ldr.h>
#include <sys/mman.h>
#include <unistd.h>

/* Public APIs used as the behavioural oracle and for setup. load/loadquery
 * are not exported by aixlibc (stub state): taken through VOLATILE pointers
 * and guarded, the kloader-dl.c pattern (at -O1 the compiler otherwise
 * folds a null-function check away). dlopen/dlsym/dlclose are exported
 * everywhere (stubs under aixemu), so they are called directly. */
void *load(const char *, unsigned, const char *);
int loadquery(int, void *, unsigned);
int loadbind(int, void *, void *);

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
 * _Errno() is __attribute__((const)), so the macro alone can be cached
 * across a call. Preset to a distinctive value, it answers "did this call
 * touch errno?". */
static int *errno_cell(void) { return _Errno(); }

/* --- containment (kloader-block.c pattern, extended to SIGILL/SIGBUS) ---
 * sigsetjmp's second argument is 1 (save the signal mask) AND the handlers
 * run with SA_NODEFER: siglongjmp leaves the handler without the mask
 * restoration a normal return performs, so a blocked SIGSEGV would make the
 * next fault re-execute its instruction forever (the hang round 2 measured).
 * Windows are never nested: a candidate call, a descriptor read, a module
 * list dump and a call through a returned pointer each get their own. */
static sigjmp_buf faultjb;
static volatile int faultarmed;
static volatile int faultsig;
static volatile unsigned long faultaddr; /* si_addr: what the entry chased */
static int nfaults;		       /* faults contained so far */

static void onfault(int s, siginfo_t *si, void *uc)
{
	(void)uc;
	if (faultarmed) {
		nfaults++;
		faultsig = s;
		faultaddr = (unsigned long)(uintptr_t)si->si_addr;
		siglongjmp(faultjb, 1);
	}
	static const char msg[] =
	    "kblock-call: fatal signal outside a recovery window\n";
	(void)!write(2, msg, sizeof msg - 1);
	_exit(90);
}

static void onalrm(int s)
{
	(void)s;
	static const char msg[] = "kblock-call: 10s self-alarm (hang)\n";
	(void)!write(2, msg, sizeof msg - 1);
	_exit(92);
}

static void arm_handlers(void)
{
	struct sigaction sa;
	sigemptyset(&sa.sa_mask);
	sa.sa_flags = SA_SIGINFO | SA_NODEFER;
	sa.sa_sigaction = onfault;
	sigaction(SIGSEGV, &sa, 0);
	sigaction(SIGILL, &sa, 0);
	sigaction(SIGBUS, &sa, 0);
	sa.sa_flags = SA_NODEFER;
	sa.sa_sigaction = 0;
	sa.sa_handler = onalrm;
	sigaction(SIGALRM, &sa, 0);
}

/* Call an XCOFF function descriptor with three 64-bit register arguments
 * (r3, r4, r5) inside a recovery window. Returns 1 if the call returned
 * (*ret = result), 0 if it faulted (faultsig holds the signal). This is the
 * same descriptor-call sequence the compiler emits for any indirect call
 * through a function pointer on AIX: r2 = desc[1] (TOC), branch to desc[0]. */
static int call_desc(unsigned long desc, unsigned long a, unsigned long b,
		     unsigned long c, unsigned long *ret)
{
	void *volatile p = (void *)desc;
	faultsig = 0;
	faultarmed = 1;
	if (sigsetjmp(faultjb, 1) == 0) {
		*ret = ((long (*)(unsigned long, unsigned long, unsigned long))p)(
		    a, b, c);
		faultarmed = 0;
		return 1;
	}
	faultarmed = 0;
	return 0;
}

/* Read n words from p inside a recovery window. Returns n on success, 0 on
 * fault (faultsig holds the signal). */
static int safe_read(void *p, unsigned long *out, int n)
{
	faultsig = 0;
	faultarmed = 1;
	if (sigsetjmp(faultjb, 1) == 0) {
		const volatile unsigned char *q =
		    (const volatile unsigned char *)p;
		for (int i = 0; i < n; i++)
			out[i] = *(const volatile unsigned long *)(q + i * 8);
		faultarmed = 0;
		return n;
	}
	faultarmed = 0;
	return 0;
}

/* --- module list (the public loadquery oracle) -------------------------- */
typedef struct {
	int status; /* 0 ok, 1 unavailable, 2 failed/faulted */
	int n;		 /* modules in the chain */
	int greet;	 /* entries naming libgreet */
	unsigned long textorg, dataorg, datasize; /* libgreet's (0 if absent) */
	unsigned long long hash; /* over filename+textorg+dataorg of the chain */
} modlist;

static char qbuf[16384]; /* buffer handed to candidate loadquery-style calls */
static char lbuf[16384]; /* buffer for the public loadquery */

static unsigned long long fnv(unsigned long long h, const char *s)
{
	for (; *s; s++) {
		h ^= (unsigned char)*s;
		h *= 0x100000001b3ULL;
	}
	return h;
}

static unsigned long long fnv_word(unsigned long long h, unsigned long w)
{
	h ^= w;
	h *= 0x100000001b3ULL;
	h ^= w >> 32;
	h *= 0x100000001b3ULL;
	return h;
}

/* Walk an ld_info chain inside our own buffer. Bounded: 32 entries, and
 * every chain step must stay inside the buffer. The caller MUST hold a
 * recovery window (the buffer may have been written by an unknown entry). */
static void scan_chain_inner(const char *buf, unsigned cap, modlist *out)
{
	memset(out, 0, sizeof *out);
	int n = 0;
	unsigned long long h = 0xcbf29ce484222325ULL;
	for (const struct ld_info *lp = (const struct ld_info *)buf;
	     lp && n < 32;
	     lp = lp->ldinfo_next
		     ? (const struct ld_info *)
			((const char *)lp + lp->ldinfo_next)
		     : 0,
	     n++) {
		const char *lpb = (const char *)lp;
		if (lpb < buf || lpb + 64 > buf + cap)
			break; /* chain step left the buffer */
		const char *fn = lp->ldinfo_filename;
		int printable = 1;
		for (const char *q = fn; q < buf + cap; q++) {
			if (!*q)
				break;
			if (*q < 32 || *q > 126) {
				printable = 0;
				break;
			}
		}
		if (!printable)
			break; /* not an ld_info chain */
		int m = strstr(fn, "libgreet") != 0;
		out->greet += m;
		if (m) {
			out->textorg = (unsigned long)lp->ldinfo_textorg;
			out->dataorg = (unsigned long)lp->ldinfo_dataorg;
			out->datasize = lp->ldinfo_datasize;
		}
		h = fnv(h, fn);
		h = fnv_word(h, (unsigned long)lp->ldinfo_textorg);
		h = fnv_word(h, (unsigned long)lp->ldinfo_dataorg);
	}
	out->n = n;
	out->hash = h;
	out->status = 0;
}

/* Like scan_chain_inner, but inside its own recovery window (for buffers
 * written by candidate entries). */
static int scan_chain_contained(const char *buf, unsigned cap, modlist *out)
{
	faultsig = 0;
	faultarmed = 1;
	if (sigsetjmp(faultjb, 1) == 0) {
		scan_chain_inner(buf, cap, out);
		faultarmed = 0;
		return 0;
	}
	faultarmed = 0;
	out->status = 2;
	return -1;
}

/* Dump the loaded-module list through the PUBLIC loadquery (the safe oracle)
 * and hash it. Returns 0 on success; out->status is 1 when loadquery is not
 * provided and 2 when the call fails or faults (the CONTAMINATED indicator).
 * Bounded and contained like everything else here. */
static int dump_modules(const char *tag, modlist *out)
{
	void *volatile p_lq = (void *)loadquery;
	if (!p_lq) {
		obs("loadquery not provided: module list unavailable (%s)",
		    tag);
		out->status = 1;
		return -1;
	}
	int (*lq)(int, void *, unsigned) =
	    (int (*)(int, void *, unsigned))p_lq;
	memset(lbuf, 0, sizeof lbuf);
	faultsig = 0;
	faultarmed = 1;
	if (sigsetjmp(faultjb, 1) == 0) {
		int r = lq(L_GETINFO, lbuf, sizeof lbuf);
		int e = *errno_cell();
		if (r == -1) {
			faultarmed = 0;
			obs("loadquery(%s): r=-1 errno=%d", tag, e);
			out->status = 2;
			return -1;
		}
		scan_chain_inner(lbuf, sizeof lbuf, out);
		faultarmed = 0;
		obs("list(%s): %d modules, libgreet=%d hash=%#llx", tag,
		    out->n, out->greet, out->hash);
		if (out->greet)
			obs("list(%s): libgreet textorg=%#lx dataorg=%#lx "
			    "datasize=%u",
			    tag, out->textorg, out->dataorg, out->datasize);
		return 0;
	}
	faultarmed = 0;
	obs("list(%s): FAULT (signal %d at %#lx) -- loader state damaged",
	    tag, faultsig, faultaddr);
	out->status = 2;
	return -1;
}

/* Call a symbol address returned by a candidate (or by the public dlsym)
 * inside a recovery window: r3 = a string, r4/r5 = 0. Used for greet()
 * (returns the printf char count, prints the init= line) and for anything
 * else a dlsym-like entry hands back. */
static int call_symbol(unsigned long sym, const char *arg, unsigned long *ret)
{
	return call_desc(sym, (unsigned long)(unsigned long)arg, 0, 0, ret);
}

/* Public dlopen, with dlerror captured once (the one-shot pattern). */
static void *pub_dlopen(const char *path)
{
	void *h = dlopen(path, RTLD_NOW | RTLD_MEMBER);
	char *m = dlerror();
	if (!h)
		obs("dlopen(%s) failed: h=0 errno=%d dlerror=%s", path, errno,
		    m ? m : "(null)");
	return h;
}

/* Public dlsym inside a recovery window (a candidate handle may be bogus). */
static void *safe_dlsym(unsigned long handle, const char *name)
{
	void *volatile pd = (void *)dlsym;
	unsigned long g = 0;
	int ok = call_desc((unsigned long)pd, handle,
			   (unsigned long)(unsigned long)name, 0, &g);
	if (!ok) {
		obs("dlsym(%#lx, \"%s\") FAULTED (signal %d at %#lx)",
		    handle, name, faultsig, faultaddr);
		return 0;
	}
	return (void *)g;
}

/* Did the loaded module's constructor run? A public dlopen of the module
 * (already loaded after a load-family candidate) yields a handle; dlsym
 * "greet" and a contained call print the init= line: 42 proves the
 * constructor ran, 0 proves it did not. Observation only, never a verdict
 * input: it separates load from loadAndInit-like entries. ctor_probe runs
 * AFTER the candidate call, which may have damaged the loader state, so
 * every public call here gets its own recovery window: a fault outside
 * one would _exit(90) with no verdict printed. */
static void ctor_probe(void)
{
	void *h = 0;
	faultsig = 0;
	faultarmed = 1;
	if (sigsetjmp(faultjb, 1) == 0) {
		h = pub_dlopen("./libgreet.a(shr_64.o)");
		faultarmed = 0;
	} else {
		faultarmed = 0;
		obs("ctor probe: dlopen FAULTED (signal %d at %#lx)",
		    faultsig, faultaddr);
		return;
	}
	if (!h)
		return; /* pub_dlopen already observed the failure */
	void *g = safe_dlsym((unsigned long)h, "greet"); /* contained */
	if (g) {
		unsigned long r = 0;
		int ok = call_symbol((unsigned long)g, "probe", &r);
		if (ok)
			obs("ctor probe: greet(\"probe\") = %#lx -- the "
			    "init= line above shows whether the constructor "
			    "ran (42=ran, 0=not)",
			    r);
		else
			obs("ctor probe: call through dlsym'd greet FAULTED "
			    "(signal %d at %#lx)",
			    faultsig, faultaddr);
	} else {
		obs("ctor probe: dlsym(h, \"greet\") = 0 errno=%d", errno);
	}
	faultsig = 0;
	faultarmed = 1;
	if (sigsetjmp(faultjb, 1) == 0) {
		dlclose(h);
		faultarmed = 0;
	} else {
		faultarmed = 0;
		obs("ctor probe: dlclose FAULTED (signal %d at %#lx)",
		    faultsig, faultaddr);
	}
}

/* ---- shape implementations ---------------------------------------------
 * Each returns the verdict string for its (entry, shape) run. Every
 * candidate call is contained; after it, the module list is dumped and
 * errno/return recorded; the final dump doubles as the contamination check.
 * Verdict precedence: candidate fault -> FAULT/CONTAMINATED; then the
 * shape's match rule; else NO-MATCH with the observed reason. */

/* Shape 0: loadquery-like. entry(cmd, buf, len) for the read-only L_* query
 * commands. Match: a command returns an ld_info chain identical to the
 * public loadquery list (same count, same filename/textorg/dataorg hash). */
static const char *shape0(unsigned long desc)
{
	static char vbuf[128];
	obs("shape0 loadquery-like: entry(cmd, buf, len), cmds 1..8 "
	    "(sys/ldr.h L_*), buf %u bytes",
	    (unsigned)sizeof qbuf);
	modlist pre;
	dump_modules("pre", &pre);
	int matched_cmd = -1, any_ret = 0, n_fault = 0;
	for (int cmd = 1; cmd <= 8; cmd++) {
		memset(qbuf, 0, sizeof qbuf);
		*errno_cell() = 4242;
		unsigned long r = 0;
		int ok = call_desc(desc, (unsigned long)cmd,
				   (unsigned long)(unsigned long)qbuf,
				   sizeof qbuf, &r);
		if (!ok) {
			obs("cmd %d: FAULT (signal %d at %#lx)", cmd,
			    faultsig, faultaddr);
			n_fault++;
			continue;
		}
		any_ret = 1;
		modlist m;
		int rc = scan_chain_contained(qbuf, sizeof qbuf, &m);
		int chainish = (rc == 0) && m.n > 0;
		obs("cmd %d: r=%#lx errno=%d w0=%#lx s=\"%.24s\" chain=%d "
		    "(n=%d greet=%d hash=%#llx)",
		    cmd, r, *errno_cell(), *(unsigned long *)qbuf,
		    (char *)qbuf, chainish, m.n, m.greet, m.hash);
		if (chainish && pre.status == 0 && m.n == pre.n &&
		    m.hash == pre.hash) {
			matched_cmd = cmd;
			break;
		}
	}
	modlist post;
	dump_modules("post", &post);
	if (post.status != 0)
		return "CONTAMINATED";
	if (matched_cmd >= 0) {
		snprintf(vbuf, sizeof vbuf,
			 "IDENTIFIED-as-loadquery (cmd %d returns the public "
			 "list)",
			 matched_cmd);
		return vbuf;
	}
	if (!any_ret)
		return "FAULT";
	snprintf(vbuf, sizeof vbuf,
		 "NO-MATCH (%d of 8 cmds faulted; no returned chain matches "
		 "the public list)",
		 n_fault);
	return vbuf;
}

/* Shapes 1 and 4 share the public-load setup; shapes 2 and 3 the public
 * dlopen setup. Setup failure yields SETUP-FAULT; a missing load (stub
 * state) yields SETUP-SKIP. */

/* Shape 1: loadbind-like. After a public load (module registered, e = its
 * data base): entry(0, e, e) -- the public loadbind(0, entry, entry) shape.
 * Match: r=0 with errno untouched and the list unchanged (the public call
 * returns 0 and changes nothing). Weak on its own: ties are broken
 * cross-entry in the report. */
static const char *shape1(unsigned long desc)
{
	static char vbuf[128];
	const char *path = "./libgreet.a(shr_64.o)";
	obs("shape1 loadbind-like: public load setup, then entry(0, e, e)");
	void *volatile p_load = (void *)load;
	if (!p_load)
		return "SETUP-SKIP (load not provided)";
	*errno_cell() = 4242;
	unsigned long e = 0;
	if (!call_desc((unsigned long)p_load,
		       (unsigned long)(unsigned long)path, 0x100, 0, &e)) {
		snprintf(vbuf, sizeof vbuf,
			 "SETUP-FAULT (public load faulted: signal %d at "
			 "%#lx)",
			 faultsig, faultaddr);
		return vbuf;
	}
	if (!e) {
		snprintf(vbuf, sizeof vbuf,
			 "SETUP-FAULT (public load failed: e=0 errno=%d)",
			 *errno_cell());
		return vbuf;
	}
	obs("setup: public load = %#lx errno=%d", e, *errno_cell());
	modlist pre;
	dump_modules("pre", &pre);
	*errno_cell() = 4242;
	unsigned long r = 0;
	int ok = call_desc(desc, 0, e, e, &r);
	if (!ok) {
		obs("call: FAULT (signal %d at %#lx)", faultsig, faultaddr);
		modlist post;
		dump_modules("post", &post);
		return post.status != 0 ? "CONTAMINATED" : "FAULT";
	}
	int e_after = *errno_cell();
	obs("call: r=%#lx errno=%d (%s)", r, e_after,
	    e_after == 4242 ? "untouched" : "touched");
	modlist post;
	dump_modules("post", &post);
	if (post.status != 0)
		return "CONTAMINATED";
	if (r == 0 && e_after == 4242 && post.greet == pre.greet)
		return "IDENTIFIED-as-loadbind (weak)";
	snprintf(vbuf, sizeof vbuf,
		 "NO-MATCH (r=%#lx errno=%d greet %d->%d)", r, e_after,
		 pre.greet, post.greet);
	return vbuf;
}

/* Shape 2: dlsym-like. After a public dlopen (h = handle): entry(h,
 * "greet"). Match: a nonzero symbol address comes back AND calling it
 * works (greet prints its hello line and returns > 0). */
static const char *shape2(unsigned long desc)
{
	static char vbuf[128];
	obs("shape2 dlsym-like: public dlopen setup, then entry(h, \"greet\")");
	void *h = pub_dlopen("./libgreet.a(shr_64.o)");
	if (!h)
		return "SETUP-FAULT (public dlopen failed)";
	obs("setup: dlopen handle=%p errno=%d", h, errno);
	modlist pre;
	dump_modules("pre", &pre);
	*errno_cell() = 4242;
	unsigned long r1 = 0;
	int ok = call_desc(desc, (unsigned long)(unsigned long)h,
			   (unsigned long)(unsigned long)"greet", 0, &r1);
	if (!ok) {
		obs("call: FAULT (signal %d at %#lx)", faultsig, faultaddr);
		modlist post;
		dump_modules("post", &post);
		return post.status != 0 ? "CONTAMINATED" : "FAULT";
	}
	int e_after = *errno_cell();
	obs("call: r=%#lx errno=%d (%s)", r1, e_after,
	    e_after == 4242 ? "untouched" : "touched");
	int call_ok = 0;
	unsigned long r2 = 0;
	if (r1 != 0) {
		call_ok = call_symbol(r1, "probe", &r2);
		if (call_ok)
			obs("call through returned pointer = %#lx (the "
			    "init= line above)",
			    r2);
		else
			obs("call through returned pointer FAULTED (signal "
			    "%d)",
			    faultsig);
	}
	modlist post;
	dump_modules("post", &post);
	if (post.status != 0)
		return "CONTAMINATED";
	if (r1 != 0 && call_ok && r2 > 0)
		return "IDENTIFIED-as-dlsym";
	snprintf(vbuf, sizeof vbuf,
		 "NO-MATCH (r=%#lx call_ok=%d r2=%#lx)", r1, call_ok, r2);
	return vbuf;
}

/* Shape 3: dlclose-like (destructive, runs last). After a public dlopen:
 * entry(h, 0, 0). Match: r=0 AND the public dlclose(h) afterwards reports
 * the handle already closed (nonzero) -- the discriminator that separates a
 * real close from any entry that merely returns 0 for the arguments (e.g.
 * a loadquery-style cmd-3 no-op with a NULL buffer). */
static const char *shape3(unsigned long desc)
{
	static char vbuf[128];
	obs("shape3 dlclose-like: public dlopen setup, then entry(h, 0, 0) "
	    "[destructive]");
	void *h = pub_dlopen("./libgreet.a(shr_64.o)");
	if (!h)
		return "SETUP-FAULT (public dlopen failed)";
	obs("setup: dlopen handle=%p errno=%d", h, errno);
	modlist pre;
	dump_modules("pre", &pre);
	*errno_cell() = 4242;
	unsigned long r = 0;
	int ok = call_desc(desc, (unsigned long)(unsigned long)h, 0, 0, &r);
	if (!ok) {
		obs("call: FAULT (signal %d at %#lx)", faultsig, faultaddr);
		modlist post;
		dump_modules("post", &post);
		return post.status != 0 ? "CONTAMINATED" : "FAULT";
	}
	int e_after = *errno_cell();
	obs("call: r=%#lx errno=%d (%s)", r, e_after,
	    e_after == 4242 ? "untouched" : "touched");
	modlist post;
	dump_modules("post", &post);
	if (post.status != 0)
		return "CONTAMINATED";
	obs("list effect: libgreet %d -> %d", pre.greet, post.greet);
	int rp = -999;
	if (r == 0) {
		rp = dlclose(h);
		obs("public dlclose(h) after candidate: r=%d errno=%d "
		    "(0 => candidate did NOT close it; nonzero => it did)",
		    rp, errno);
	}
	if (r == 0 && rp != 0)
		return "IDENTIFIED-as-dlclose";
	snprintf(vbuf, sizeof vbuf,
		 "NO-MATCH (r=%#lx errno=%d public-close r=%d)", r, e_after,
		 rp);
	return vbuf;
}

/* Shape 4: unload-like (destructive, runs last). After a public load:
 * entry(e, 0, 0) -- the public unload(entry) shape. Match: r=0 with errno
 * untouched and the list unchanged (round 1 measured that the public unload
 * leaves the module listed). Weak on its own, like shape 1. */
static const char *shape4(unsigned long desc)
{
	static char vbuf[128];
	const char *path = "./libgreet.a(shr_64.o)";
	obs("shape4 unload-like: public load setup, then entry(e, 0, 0) "
	    "[destructive]");
	void *volatile p_load = (void *)load;
	if (!p_load)
		return "SETUP-SKIP (load not provided)";
	*errno_cell() = 4242;
	unsigned long e = 0;
	if (!call_desc((unsigned long)p_load,
		       (unsigned long)(unsigned long)path, 0x100, 0, &e)) {
		snprintf(vbuf, sizeof vbuf,
			 "SETUP-FAULT (public load faulted: signal %d at "
			 "%#lx)",
			 faultsig, faultaddr);
		return vbuf;
	}
	if (!e) {
		snprintf(vbuf, sizeof vbuf,
			 "SETUP-FAULT (public load failed: e=0 errno=%d)",
			 *errno_cell());
		return vbuf;
	}
	obs("setup: public load = %#lx errno=%d", e, *errno_cell());
	modlist pre;
	dump_modules("pre", &pre);
	*errno_cell() = 4242;
	unsigned long r = 0;
	int ok = call_desc(desc, e, 0, 0, &r);
	if (!ok) {
		obs("call: FAULT (signal %d at %#lx)", faultsig, faultaddr);
		modlist post;
		dump_modules("post", &post);
		return post.status != 0 ? "CONTAMINATED" : "FAULT";
	}
	int e_after = *errno_cell();
	obs("call: r=%#lx errno=%d (%s)", r, e_after,
	    e_after == 4242 ? "untouched" : "touched");
	modlist post;
	dump_modules("post", &post);
	if (post.status != 0)
		return "CONTAMINATED";
	obs("list effect: libgreet %d -> %d (public unload leaves the list "
	    "unchanged)",
	    pre.greet, post.greet);
	if (r == 0 && e_after == 4242 && post.greet == pre.greet)
		return "IDENTIFIED-as-unload (weak)";
	snprintf(vbuf, sizeof vbuf,
		 "NO-MATCH (r=%#lx errno=%d greet %d->%d)", r, e_after,
		 pre.greet, post.greet);
	return vbuf;
}

/* Shapes 5 and 7: load-like (5) and verify0 (7, entry 0 only). Fresh
 * process, nothing loaded: entry(path, L_LOADMEMBER=0x100, 0). Match:
 * nonzero return inside the module's data region, libgreet registered
 * (0->1), and -- for the idempotence cross-check -- the public load()
 * afterwards returns the same value. Shape 7 frames the same evidence as
 * the re-verification of the documented +0=load contract. */
static const char *shape5(unsigned long desc, int verify)
{
	static char vbuf[160];
	const char *path = "./libgreet.a(shr_64.o)";
	obs("shape%d %s: entry(\"%s\", L_LOADMEMBER=0x100, 0) [mutating]",
	    verify ? 7 : 5, verify ? "verify0 (+0=load re-verification)"
				   : "load-like",
	    path);
	modlist pre;
	dump_modules("pre", &pre);
	*errno_cell() = 4242;
	unsigned long r = 0;
	int ok = call_desc(desc, (unsigned long)(unsigned long)path, 0x100, 0,
			   &r);
	if (!ok) {
		obs("call: FAULT (signal %d at %#lx)", faultsig, faultaddr);
		modlist post;
		dump_modules("post", &post);
		return post.status != 0 ? "CONTAMINATED" : "FAULT";
	}
	int e_after = *errno_cell();
	obs("call: r=%#lx errno=%d (%s)", r, e_after,
	    e_after == 4242 ? "untouched" : "touched");
	modlist post;
	dump_modules("post", &post);
	if (post.status != 0)
		return "CONTAMINATED";
	if (r == 0) {
		snprintf(vbuf, sizeof vbuf,
			 "NO-MATCH (r=0: module not loaded, errno=%d)",
			 e_after);
		return vbuf;
	}
	int in_data = post.greet > 0 && r >= post.dataorg &&
		      r < post.dataorg + post.datasize;
	obs("result: r=%#lx vs libgreet textorg=%#lx dataorg=%#lx datasize=%u"
	    " -> r %s the data region",
	    r, post.textorg, post.dataorg, post.datasize,
	    in_data ? "IS in" : "is NOT in");
	/* Idempotence cross-check: the public load() again. */
	unsigned long r2 = 0;
	int have_load = 0;
	{
		void *volatile p_load = (void *)load;
		if (p_load) {
			have_load = 1;
			*errno_cell() = 4242;
			r2 = (unsigned long)
			    ((void *(*)(const char *, unsigned,
					const char *))p_load)(path, 0x100, 0);
			obs("public load again = %#lx (candidate %#lx, "
			    "same=%d) errno=%d",
			    r2, r, r2 == r, *errno_cell());
		}
	}
	/* Constructor state (observation only): load does not run them,
	 * loadAndInit-like entries do. */
	ctor_probe();
	if (in_data && post.greet > 0 && pre.greet == 0 &&
	    (!have_load || r2 == r)) {
		if (verify)
			return "IDENTIFIED-as-load (+0=load contract "
			       "REPRODUCED: data-base return, registration, "
			       "public-load idempotence)";
		return "IDENTIFIED-as-load";
	}
	snprintf(vbuf, sizeof vbuf,
		 "NO-MATCH (r=%#lx in_data=%d greet %d->%d same=%d)", r,
		 in_data, pre.greet, post.greet, r2 == r);
	return vbuf;
}

/* Shape 6: dlopen-like. Fresh process: entry(path, RTLD_NOW|RTLD_MEMBER, 0).
 * Match: nonzero return, libgreet registered, and constructor evidence --
 * dlsym(returned handle, "greet") works and the call prints init=42 (the
 * public dlopen contract: small-int handle, constructors run, registers). */
static const char *shape6(unsigned long desc)
{
	static char vbuf[160];
	const char *path = "./libgreet.a(shr_64.o)";
	unsigned flags = (unsigned)(RTLD_NOW | RTLD_MEMBER);
	obs("shape6 dlopen-like: entry(\"%s\", RTLD_NOW|RTLD_MEMBER=%#x, 0) "
	    "[mutating]",
	    path, flags);
	modlist pre;
	dump_modules("pre", &pre);
	*errno_cell() = 4242;
	unsigned long r = 0;
	int ok = call_desc(desc, (unsigned long)(unsigned long)path, flags, 0,
			   &r);
	if (!ok) {
		obs("call: FAULT (signal %d at %#lx)", faultsig, faultaddr);
		modlist post;
		dump_modules("post", &post);
		return post.status != 0 ? "CONTAMINATED" : "FAULT";
	}
	int e_after = *errno_cell();
	obs("call: r=%#lx errno=%d (%s) r-nature: %s", r, e_after,
	    e_after == 4242 ? "untouched" : "touched",
	    r != 0 && r < 0x10000 ? "small int (handle-like)"
				  : "pointer-like");
	modlist post;
	dump_modules("post", &post);
	if (post.status != 0)
		return "CONTAMINATED";
	if (r == 0) {
		snprintf(vbuf, sizeof vbuf,
			 "NO-MATCH (r=0: module not loaded, errno=%d)",
			 e_after);
		return vbuf;
	}
	/* Constructor evidence through the returned handle. */
	int ctor_ok = 0;
	if (r < 0x10000000) {
		void *g = safe_dlsym(r, "greet");
		obs("dlsym(r=%#lx, \"greet\") = %p errno=%d", r, g, errno);
		if (g) {
			unsigned long r2 = 0;
			ctor_ok = call_symbol((unsigned long)g, "probe", &r2);
			if (ctor_ok)
				obs("greet(\"probe\") via candidate handle = "
				    "%#lx (init= line above: 42 => "
				    "constructor ran)",
				    r2);
			else
				obs("greet call via candidate handle FAULTED "
				    "(signal %d at %#lx)",
				    faultsig, faultaddr);
		}
	}
	ctor_probe();
	if (post.greet > 0 && pre.greet == 0 && ctor_ok)
		return "IDENTIFIED-as-dlopen";
	snprintf(vbuf, sizeof vbuf,
		 "NO-MATCH (r=%#lx greet %d->%d ctor_ok=%d)", r, pre.greet,
		 post.greet, ctor_ok);
	return vbuf;
}

/* Shape 10: r2sweep -- sweep the r2 (TOC-register) value over the region
 * around the block, calling the entry with the load shape. The prologue
 * write target is r2+0x400 (proven), and one load-path fault sat at
 * r2-0xaa0 with r2=block; the fault-address pattern over the sweep shows
 * what structure the entry expects r2 to point at -- and whether ANY
 * anchor makes a real call (a nonzero return + module registration). */
static const char *shape10(unsigned long desc)
{
	unsigned long w[2] = { 0, 0 };
	if (safe_read((void *)desc, w, 2) != 2)
		return "SWEEP-FAIL (descriptor unreadable)";
	char *blk = *(char **)((char *)&errno + 16);
	if (!blk)
		return "SWEEP-FAIL (no block)";
	unsigned long blockp = (unsigned long)(unsigned long)blk;
	const char *path = "./libgreet.a(shr_64.o)";
	obs("shape10 r2sweep: entry(path,0x100,0), r2 = block+k*0x100, "
	    "k=0..20; fn=%#lx toc=%#lx block=%#lx",
	    w[0], w[1], blockp);
	int nret = 0;
	for (int k = 0; k <= 20; k++) {
		unsigned long fake[2] = { w[0],
					  blockp + (unsigned long)k * 0x100 };
		unsigned long r = 0;
		*errno_cell() = 4242;
		int ok = call_desc((unsigned long)fake,
				   (unsigned long)(unsigned long)path, 0x100,
				   0, &r);
		if (ok) {
			nret++;
			obs("k=%2d r2=block+%#lx: RETURNED r=%#lx errno=%d",
			    k, (unsigned long)k * 0x100, r, *errno_cell());
		} else {
			long off = (long)((signed long)faultaddr -
					  (signed long)blockp);
			obs("k=%2d r2=block+%#lx: FAULT signal %d at %#lx "
			    "(block%+ld)",
			    k, (unsigned long)k * 0x100, faultsig, faultaddr,
			    off);
		}
	}
	/* What did the calls write into the block region? The k=0 call's
	 * prologue write to block+0x400 persists (the process survived);
	 * dump the neighbourhood to see what the entry stores there. */
	{
		for (unsigned long off = 0x380; off <= 0x480; off += 0x40) {
			unsigned long buf[8] = { 0 };
			int n = safe_read((void *)(blockp + off), buf, 8);
			if (n != 8) {
				obs("block+%#lx: read FAULT", off);
				continue;
			}
			obs("post block+%#lx: [%#lx] [%#lx] [%#lx] [%#lx] "
			    "[%#lx] [%#lx] [%#lx] [%#lx]",
			    off, buf[0], buf[1], buf[2], buf[3], buf[4],
			    buf[5], buf[6], buf[7]);
		}
	}
	modlist post;
	dump_modules("post", &post);
	static char vbuf[80];
	snprintf(vbuf, sizeof vbuf,
		 "SWEEP-DONE (%d of 21 returned; libgreet=%d)", nret,
		 post.greet);
	return vbuf;
}

/* Shape 11: blockconv -- provision the pages below the block with anonymous
 * memory, then call the entry with r2=block and the load shape. The load
 * path faults at block-0xaa0 (the unmapped page below the block): if that
 * region holds per-process loader state the entry expects (e.g. an empty
 * module list), mapping it lets the call proceed -- and where it proceeds
 * to tells us what the load path really needs. Bounded: 4 pages, one call. */
static const char *shape11(unsigned long desc)
{
	unsigned long w[2] = { 0, 0 };
	if (safe_read((void *)desc, w, 2) != 2)
		return "CONV-FAIL (descriptor unreadable)";
	char *blk = *(char **)((char *)&errno + 16);
	if (!blk)
		return "CONV-FAIL (no block)";
	unsigned long blockp = (unsigned long)(unsigned long)blk;
	obs("shape11 blockconv: block=%#lx fn=%#lx", blockp, w[0]);
	int nmap = 0;
	for (int k = 1; k <= 4; k++) {
		void *a = (void *)(unsigned long)
			  ((blockp & ~0xffful) - (unsigned long)k * 0x1000);
		void *m = mmap(a, 0x1000, PROT_READ | PROT_WRITE,
			       MAP_PRIVATE | MAP_FIXED, -1, 0);
		obs("mmap %#lx: %s", (unsigned long)(unsigned long)a,
		    m == a	 ? "ok"
		    : m == MAP_FAILED ? "FAILED"
				      : "other");
		if (m == a)
			nmap++;
	}
	const char *path = "./libgreet.a(shr_64.o)";
	unsigned long fake[2] = { w[0], blockp };
	unsigned long r = 0;
	*errno_cell() = 4242;
	int ok = call_desc((unsigned long)fake,
			   (unsigned long)(unsigned long)path, 0x100, 0, &r);
	static char vbuf[96];
	if (ok) {
		obs("call (r2=block, path, 0x100, 0): RETURNED r=%#lx "
		    "errno=%d",
		    r, *errno_cell());
		modlist post;
		dump_modules("post", &post);
		snprintf(vbuf, sizeof vbuf,
			 "CONV-RETURNED (r=%#lx libgreet=%d, %d pages mapped)",
			 r, post.greet, nmap);
		return vbuf;
	}
	obs("call: FAULT signal %d at %#lx (block%+ld)", faultsig, faultaddr,
	    (long)((signed long)faultaddr - (signed long)blockp));
	snprintf(vbuf, sizeof vbuf, "CONV-FAULT (%d pages mapped)", nmap);
	return vbuf;
}

static const char *shape_names[12] = {
	"loadquery-like", "loadbind-like", "dlsym-like", "dlclose-like",
	"unload-like",    "load-like",	 "dlopen-like",   "verify0",
	"selftest",	     "memdiag",	     "r2sweep",	  "blockconv",
};

/* Shape 8: selftest -- NO entry calls; proves the call machinery itself.
 * If this passes, a faulting entry call is the entry's behaviour, not a
 * broken descriptor-call sequence. */
static const char *shape8(void)
{
	obs("shape8 selftest: call_desc through known descriptors");
	const char *path = "./libgreet.a(shr_64.o)";
	void *volatile p_load = (void *)load;
	if (!p_load)
		return "SETUP-SKIP (load not provided)";
	unsigned long ld = (unsigned long)p_load;
	unsigned long w[2] = { 0, 0 };
	int rd = safe_read((void *)ld, w, 2);
	obs("load descriptor %#lx: %s w0=%#lx w1=%#lx", ld,
	    rd == 2 ? "readable" : "FAULT", w[0], w[1]);
	*errno_cell() = 4242;
	unsigned long r = 0;
	int ok = call_desc(ld, (unsigned long)(unsigned long)path, 0x100, 0,
			   &r);
	obs("call_desc(load-desc, path, 0x100, 0) = %#lx ok=%d errno=%d", r,
	    ok, *errno_cell());
	if (!ok || !r)
		return "SELFTEST-FAIL (call_desc through load's descriptor)";
	void *h = pub_dlopen(path);
	if (!h)
		return "SELFTEST-FAIL (public dlopen)";
	void *g = safe_dlsym((unsigned long)h, "greet");
	obs("safe_dlsym(h=%p, \"greet\") = %p", h, g);
	if (!g)
		return "SELFTEST-FAIL (dlsym through call_desc)";
	unsigned long r2 = 0;
	int ok2 = call_symbol((unsigned long)g, "probe", &r2);
	obs("call_symbol(greet, \"probe\") = %#lx ok=%d", r2, ok2);
	if (!ok2 || !r2)
		return "SELFTEST-FAIL (call through dlsym'd symbol)";
	dlclose(h);
	/* Calibration for entry identification: the PUBLIC loadbind with
	 * NULL export/import pointers. If this faults, a block entry that
	 * faults on (x, 0, 0) shapes but returns 0 for (0, ptr, ptr) is
	 * behaving exactly like the public loadbind. Contained: it may
	 * fault. */
	{
		void *volatile p_lb = (void *)loadbind;
		if (p_lb) {
			unsigned long rb = 0;
			*errno_cell() = 4242;
			int okb = call_desc((unsigned long)p_lb, 0, 0, 0, &rb);
			if (okb)
				obs("public loadbind(0, 0, 0) = %#lx errno=%d",
				    rb, *errno_cell());
			else
				obs("public loadbind(0, 0, 0) FAULTED (signal "
				    "%d at %#lx) -- NULL pointers are chased",
				    faultsig, faultaddr);
		}
	}
	return "SELFTEST-OK (descriptor call, dlsym, symbol call all work)";
}

/* Shape 9: memdiag -- contained reads/writes only, NO real entry calls:
 * map the loader module's extent and permissions around the descriptor/TOC,
 * follow the pointers found in the TOC region, and run fake-descriptor
 * r2 discriminators (a synthetic {fn, candidate-toc} pair called with the
 * load shape: where it faults reveals whether the entry's accesses are
 * r2-relative, and which candidate anchors are viable). */
static const char *shape9(unsigned long desc)
{
	obs("shape9 memdiag: contained reads/writes around desc/TOC");
	unsigned long w[2] = { 0, 0 };
	if (safe_read((void *)desc, w, 2) != 2)
		return "MEMDIAG-FAIL (descriptor unreadable)";
	unsigned long toc = w[1];
	obs("desc=%#lx fn=%#lx toc=%#lx", desc, w[0], toc);
	for (int k = -4; k <= 8; k++) {
		unsigned long a = toc + (unsigned long)k * 0x1000;
		unsigned long v = 0;
		int n = safe_read((void *)a, &v, 1);
		obs("page %#lx (toc%+ld): %s", a, (long)k * 0x1000,
		    n ? "mapped" : "UNMAPPED");
	}
	/* TOC words around the fault offset (toc+0x400): what is in the
	 * slots? Chunks of 8 words, contained. */
	for (unsigned long off = 0x3c0; off <= 0x440; off += 0x40) {
		unsigned long buf[8] = { 0 };
		int n = safe_read((void *)(toc + off), buf, 8);
		if (n != 8) {
			obs("toc+%#lx: read FAULT (signal %d at %#lx)", off,
			    faultsig, faultaddr);
			continue;
		}
		obs("toc+%#lx: [%#lx] [%#lx] [%#lx] [%#lx] [%#lx] [%#lx] "
		    "[%#lx] [%#lx]",
		    off, buf[0], buf[1], buf[2], buf[3], buf[4], buf[5],
		    buf[6], buf[7]);
	}
	/* Write-permission test: write each slot's own value back. A fault
	 * here means the page is read-only (the entry's SIGSEGV at this
	 * offset would then be a WRITE fault, not a read of nothing). */
	for (unsigned long off = 0x3f8; off <= 0x408; off += 8) {
		unsigned long v = 0;
		if (safe_read((void *)(toc + off), &v, 1) != 1) {
			obs("write-test toc+%#lx: read FAULT", off);
			continue;
		}
		faultsig = 0;
		faultarmed = 1;
		if (sigsetjmp(faultjb, 1) == 0) {
			*(volatile unsigned long *)(toc + off) = v;
			faultarmed = 0;
			obs("write-test toc+%#lx (value %#lx): WRITABLE",
			    off, v);
		} else {
			faultarmed = 0;
			obs("write-test toc+%#lx: READ-ONLY (signal %d at "
			    "%#lx)",
			    off, faultsig, faultaddr);
		}
	}
	/* Follow the pointers stored in the toc+0x418.. region: what do
	 * they point at? */
	for (unsigned long off = 0x418; off <= 0x450; off += 8) {
		unsigned long p = 0;
		if (safe_read((void *)(toc + off), &p, 1) != 1 || !p)
			continue;
		unsigned long t[2] = { 0, 0 };
		int n = safe_read((void *)p, t, 2);
		obs("toc+%#lx -> %#lx: %s [%#lx] [%#lx]", off, p,
		    n == 2 ? "readable" : "FAULT", t[0], t[1]);
	}
	/* Write-permission map of the pages around the descriptor region
	 * (read, then write the word back unchanged): which regions of the
	 * loader module are writable? */
	unsigned long base = desc & ~0xffful;
	for (int k = -8; k <= 8; k++) {
		unsigned long pg = base + (unsigned long)k * 0x1000;
		unsigned long v = 0;
		if (safe_read((void *)pg, &v, 1) != 1) {
			obs("wmap page %#lx: UNMAPPED", pg);
			continue;
		}
		faultsig = 0;
		faultarmed = 1;
		if (sigsetjmp(faultjb, 1) == 0) {
			*(volatile unsigned long *)pg = v;
			faultarmed = 0;
			obs("wmap page %#lx: mapped WRITABLE", pg);
		} else {
			faultarmed = 0;
			obs("wmap page %#lx: mapped READ-ONLY", pg);
		}
	}
	/* The block region: is the block itself writable (it is per-process
	 * data), and is block+0x400 even mapped? */
	{
		char *blk = *(char **)((char *)&errno + 16);
		if (blk) {
			unsigned long v = 0;
			int n = safe_read((void *)(blk + 8), &v, 1);
			obs("block+8 read: %s (%#lx)", n == 1 ? "ok" : "FAULT",
			    v);
			if (n == 1) {
				faultsig = 0;
				faultarmed = 1;
				if (sigsetjmp(faultjb, 1) == 0) {
					*(volatile unsigned long *)(blk + 8) = v;
					faultarmed = 0;
					obs("block+8 write-back: WRITABLE");
				} else {
					faultarmed = 0;
					obs("block+8 write-back: READ-ONLY "
					    "(signal %d at %#lx)",
					    faultsig, faultaddr);
				}
			}
			n = safe_read((void *)(blk + 0x400), &v, 1);
			obs("block+0x400 read: %s", n == 1 ? "mapped" : "UNMAPPED");
		}
	}
	/* Fake-descriptor / argument discriminators for THIS entry, with a
	 * fault autopsy (is the fault address mapped? writable?). The r2
	 * discriminators (r2=0 -> fault at 0x400, r2=toc-0x400 -> fault at
	 * toc) reproduce the proof that the early write target is exactly
	 * r2+0x400, and the whole module region is read-only -- so the
	 * real caller must pass an r2 outside the module. The block is
	 * writable: test r2=block and r3=block variants (the docs: the +80
	 * entry is called with r3 = the block itself). */
	{
		const char *path = "./libgreet.a(shr_64.o)";
		char *blk = *(char **)((char *)&errno + 16);
		unsigned long blockp = (unsigned long)(unsigned long)blk;
		unsigned long fake_b[2] = { w[0], blockp };
		unsigned long fake_z[2] = { w[0], 0 };
		unsigned long fake_m[2] = { w[0], toc - 0x400 };
		obs("errno cell=%p block=%p", (void *)&errno, (void *)blk);
		struct {
			unsigned long desc;
			unsigned long a;
			const char *tag;
		} probes[] = {
			{ desc, (unsigned long)(unsigned long)path,
			  "desc, (path,0x100,0)" },
			{ desc, blockp, "desc, (block,0x100,0)" },
			{ (unsigned long)fake_b,
			  (unsigned long)(unsigned long)path,
			  "fake{fn,block}, (path,0x100,0)" },
			{ (unsigned long)fake_b, blockp,
			  "fake{fn,block}, (block,0x100,0)" },
			/* The write-target discriminators: r2=0 must fault
			 * at 0x400 and r2=toc-0x400 must fault at toc --
			 * the proof that the early write target is exactly
			 * r2+0x400, reproducible from this deliverable. */
			{ (unsigned long)fake_z,
			  (unsigned long)(unsigned long)path,
			  "fake{fn,0}, (path,0x100,0) -- expect FAULT at "
			  "0x400 (r2+0x400)" },
			{ (unsigned long)fake_m,
			  (unsigned long)(unsigned long)path,
			  "fake{fn,toc-0x400}, (path,0x100,0) -- expect "
			  "FAULT at toc (r2+0x400)" },
		};
		for (unsigned i = 0; i < sizeof probes / sizeof probes[0];
		     i++) {
			unsigned long r = 0;
			*errno_cell() = 4242;
			int ok = call_desc(probes[i].desc, probes[i].a, 0x100,
					   0, &r);
			if (ok) {
				obs("probe %s: RETURNED r=%#lx errno=%d",
				    probes[i].tag, r, *errno_cell());
				continue;
			}
			obs("probe %s: FAULT signal %d at %#lx", probes[i].tag,
			    faultsig, faultaddr);
			/* Autopsy the fault address: mapped? writable? */
			unsigned long v = 0;
			int n = safe_read((void *)(unsigned long)faultaddr,
					  &v, 1);
			if (n != 1) {
				obs("  autopsy %#lx: UNMAPPED", faultaddr);
				continue;
			}
			obs("  autopsy %#lx: mapped, word=%#lx", faultaddr, v);
			faultsig = 0;
			faultarmed = 1;
			if (sigsetjmp(faultjb, 1) == 0) {
				*(volatile unsigned long *)
				    (unsigned long)faultaddr = v;
				faultarmed = 0;
				obs("  autopsy %#lx: WRITABLE", faultaddr);
			} else {
				faultarmed = 0;
				obs("  autopsy %#lx: READ-ONLY (signal %d)",
				    faultaddr, faultsig);
			}
		}
	}
	/* Block fields +0x0..+0x100: what does the per-process block hold?
	 * (Looking for a field whose value could be the address a probe
	 * faulted on.) */
	{
		char *blk = *(char **)((char *)&errno + 16);
		if (blk) {
			for (unsigned long off = 0; off <= 0x100; off += 0x40) {
				unsigned long buf[8] = { 0 };
				int n = safe_read((void *)(blk + off), buf, 8);
				if (n != 8) {
					obs("block+%#lx: read FAULT", off);
					continue;
				}
				obs("block+%#lx: [%#lx] [%#lx] [%#lx] [%#lx] "
				    "[%#lx] [%#lx] [%#lx] [%#lx]",
				    off, buf[0], buf[1], buf[2], buf[3],
				    buf[4], buf[5], buf[6], buf[7]);
			}
		}
	}
	return "MEMDIAG-DONE";
}

static int parse_int(const char *s, int *out)
{
	char *end;
	long v = strtol(s, &end, 10);
	if (end == s || *end || v < -1000 || v > 1000)
		return 0;
	*out = (int)v;
	return 1;
}

int main(int argc, char **argv)
{
	setvbuf(stdout, 0, _IONBF, 0);
	if (argc < 3) {
		fprintf(stderr,
			"usage: kblock-call <entry 0..14, skip 10> "
			"<shape 0..11>\nshapes: 0 loadquery-like 1 "
			"loadbind-like 2 dlsym-like 3 dlclose-like 4 "
			"unload-like 5 load-like 6 dlopen-like 7 verify0 "
			"(entry 0 only) 8 selftest 9 memdiag 10 r2sweep "
			"11 blockconv\n");
		return 2;
	}
	int entry, shape;
	if (!parse_int(argv[1], &entry) || !parse_int(argv[2], &shape) ||
	    entry < 0 || entry > 14 || shape < 0 || shape > 11) {
		fprintf(stderr, "kblock-call: entry/shape out of range\n");
		return 2;
	}
	if (shape == 7 && entry != 0) {
		fprintf(stderr, "kblock-call: shape 7 (verify0) requires "
				"entry 0\n");
		return 2;
	}
	if (entry == 10) {
		printf("VERDICT entry=10 shape=%d(%s): SKIPPED "
		       "(+80 terminate-modules: contract known, never "
		       "called)\n",
		       shape, shape_names[shape]);
		return 0;
	}

	alarm(10); /* hang guard: a misread entry must not wedge the sweep */
	arm_handlers();

	/* The block, exactly as libc reaches it: *(&_errno + 16). */
	char *blk = *(char **)((char *)&errno + 16);
	ck(blk != 0, "block: *(&errno+16) = %p", (void *)blk);
	if (!blk) {
		printf("VERDICT entry=%d shape=%d(%s): SETUP-FAULT (no "
		       "loader block)\n",
		       entry, shape, shape_names[shape]);
		return 0;
	}
	unsigned long tablev = 0;
	if (safe_read((void *)(blk + 8), &tablev, 1) != 1 || !tablev) {
		printf("VERDICT entry=%d shape=%d(%s): SETUP-FAULT (callback "
		       "table unreadable at block+8)\n",
		       entry, shape, shape_names[shape]);
		return 0;
	}
	ck(1, "block+8: callback table = %#lx", tablev);
	unsigned long desc = 0;
	if (safe_read((void *)(tablev + entry * 8), &desc, 1) != 1 || !desc) {
		printf("VERDICT entry=%d shape=%d(%s): BAD-DESC (table slot "
		       "unreadable or NULL)\n",
		       entry, shape, shape_names[shape]);
		return 0;
	}
	unsigned long w[2] = { 0, 0 };
	if (safe_read((void *)desc, w, 2) != 2) {
		printf("VERDICT entry=%d shape=%d(%s): BAD-DESC (descriptor "
		       "at %#lx faulted, signal %d at %#lx)\n",
		       entry, shape, shape_names[shape], desc, faultsig,
		       faultaddr);
		return 0;
	}
	ck(1, "table[%d] (+%d): desc=%#lx fn=%#lx toc=%#lx", entry,
	   entry * 8, desc, w[0], w[1]);
	printf("hdr  kblock-call: entry=%d (+%d) shape=%d(%s) desc=%#lx "
	       "fn=%#lx toc=%#lx%s\n",
	       entry, entry * 8, shape, shape_names[shape], desc, w[0],
	       w[1], argc > 3 && !strcmp(argv[3], "blockr2")
			       ? " [r2=block override]"
			       : "");

	/* Optional r2 override (argv[3] = "blockr2"): call the entry with
	 * r2 = the per-process block instead of the descriptor's TOC word.
	 * The prologue write target is r2+0x400 (proven), the module region
	 * is read-only, and the block region is writable -- so r2=block is
	 * the one anchor that gets past the prologue (and entry 0 then
	 * validates r3 as a path: bogus -> 0/ENOENT, the documented load
	 * failure mode). A synthetic {fn, block} descriptor does it with
	 * no asm: the compiler's indirect-call sequence loads r2 from
	 * desc[1]. */
	if (argc > 3 && !strcmp(argv[3], "blockr2")) {
		char *blk = *(char **)((char *)&errno + 16);
		if (blk) {
			static unsigned long fake[2];
			fake[0] = w[0];
			fake[1] = (unsigned long)(unsigned long)blk;
			desc = (unsigned long)fake;
			obs("blockr2: calling through synthetic desc {fn=%#lx,"
			    " r2=block=%#lx}",
			    w[0], fake[1]);
		}
	}

	const char *verdict;
	switch (shape) {
	case 0:
		verdict = shape0(desc);
		break;
	case 1:
		verdict = shape1(desc);
		break;
	case 2:
		verdict = shape2(desc);
		break;
	case 3:
		verdict = shape3(desc);
		break;
	case 4:
		verdict = shape4(desc);
		break;
	case 5:
		verdict = shape5(desc, 0);
		break;
	case 6:
		verdict = shape6(desc);
		break;
	case 8:
		verdict = shape8();
		break;
	case 9:
		verdict = shape9(desc);
		break;
	case 10:
		verdict = shape10(desc);
		break;
	case 11:
		verdict = shape11(desc);
		break;
	default: /* 7 */
		verdict = shape5(desc, 1);
		break;
	}
	printf("VERDICT entry=%d shape=%d(%s): %s\n", entry, shape,
	       shape_names[shape], verdict);
	printf("%s kblock-call entry=%d shape=%d (%d/%d checks, %d faults "
	       "contained)\n",
	       nfail ? "FAIL" : "OK", entry, shape, ncheck - nfail, ncheck,
	       nfaults);
	return nfail ? 1 : 0;
}
