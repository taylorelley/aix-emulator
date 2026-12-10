/* aixemu: AIX process and signal kernel calls on Linux.
 * AIX values (signal numbers, sigaction/siginfo/itimerstruc layouts, the
 * 64-bit sigset bit layout -- signal s is bit s-1 of word 0) are measured
 * facts; see docs/abi/aixemu.md. */
#include "sys.h"

long kret(long r);
long xpath(long path);
void set_errno(int e);

/* ---- signal numbers ---- */
static const u8 a2l_tab[65] = { /* AIX -> Linux powerpc; 0 = no equivalent */
	[1] = 1, [2] = 2, [3] = 3, [4] = 4, [5] = 5, [6] = 6, [8] = 8, [9] = 9, [10] = 7,
	[11] = 11, [12] = 31, [13] = 13, [14] = 14, [15] = 15, [16] = 23, [17] = 19, [18] = 20,
	[19] = 18, [20] = 17, [21] = 21, [22] = 22, [23] = 29, [24] = 24, [25] = 25, [28] = 28,
	[29] = 30, [30] = 10, [31] = 12, [32] = 27, [34] = 26,
};
static u8 l2a_tab[65];

static int a2l(long s) { return s > 0 && s <= 64 ? a2l_tab[s] : 0; }
static int l2a(long s)
{
	if (!l2a_tab[1])
		for (int a = 1; a <= 64; a++)
			if (a2l_tab[a])
				l2a_tab[a2l_tab[a]] = (u8)a;
	return s > 0 && s <= 64 ? l2a_tab[s] : 0;
}

static u64 set_a2l(const u64 *aset)
{
	u64 l = 0;
	for (int a = 1; a <= 64; a++)
		if ((aset[0] >> (a - 1) & 1) && a2l(a))
			l |= 1UL << (a2l(a) - 1);
	return l;
}

static void set_l2a(u64 l, u64 *aset)
{
	aset[0] = aset[1] = aset[2] = aset[3] = 0;
	for (int s = 1; s <= 64; s++)
		if ((l >> (s - 1) & 1) && l2a(s))
			aset[0] |= 1UL << (l2a(s) - 1);
}

u64 aixemu_sig_a2l(long sig) { return a2l(sig); }
u64 aixemu_set_a2l(const u64 *aset) { return set_a2l(aset); }
void aixemu_set_l2a(u64 l, u64 *aset) { set_l2a(l, aset); }

/* ---- handlers ---- */
static u64 handler[65], hflags[65], hmask[65];

/* AIX si_code for a hardware-fault signal. VM-observed values (fact report
 * Area 1; AIX si_code namespace, sysroot/abi/macros.facts): SIGSEGV ->
 * SEGV_MAPERR 50, SIGILL -> ILL_ILLOPC 30, SIGTRAP (trap instruction) -> 8.
 * SIGBUS/SIGFPE have no VM-observed AIX code recorded here; pass the Linux
 * code through. */
static int fault_si_code(int a, int lcode)
{
	switch (a) {
	case 11: return 50; /* SIGSEGV */
	case 4:  return 30; /* SIGILL */
	case 5:  return 8;  /* SIGTRAP */
	}
	return lcode;
}

/* Translate the Linux ppc64 signal frame into the guest AIX ucontext_t.
 *
 * Linux side (the walk confirmed in main.c on_fault): the pt_regs pointer is
 * at (u8 *)uc + 168 + 56; within pt_regs the GPRs are regs[0..31],
 * nip=regs[32], msr=regs[33], ctr=regs[35], lr=regs[36], xer=regs[37],
 * ccr=regs[38], dar=regs[41].
 *
 * Guest side (AIX ucontext_t, 688 bytes; sysroot/include-aix/bits/signal.h
 * struct __context64, measured in sysroot/abi/sigcontext.facts): uc_mcontext
 * is at @48; within it gpr[32] @0, msr @256, iar @264, lr @272, ctr @280,
 * cr @288 (u32), xer @292 (u32). Measured from the ucontext pointer:
 * gpr[i] @48+8i, msr @304, iar @312, lr @320, ctr @328, cr @336, xer @340. */
static void fill_ucontext(u64 *ctx, void *uc)
{
	if (!uc)
		return;
	u64 *regs = *(u64 **)((u8 *)uc + 168 + 56);
	if (!regs)
		return;
	for (int i = 0; i < 32; i++)
		ctx[6 + i] = regs[i]; /* gpr[0..31] @48+8i */
	ctx[38] = regs[33];          /* msr @304 */
	ctx[39] = regs[32];          /* iar @312 (nip) */
	ctx[40] = regs[36];          /* lr  @320 */
	ctx[41] = regs[35];          /* ctr @328 */
	u32 *w = (u32 *)ctx;
	w[84] = (u32)regs[38];       /* cr  @336 */
	w[85] = (u32)regs[37];       /* xer @340 */
}

/* Copy the guest's (possibly handler-edited) ucontext back into the Linux
 * frame, so a handler that changes iar/gpr/lr/ctr/cr/xer resumes there on
 * return. msr is not copied: Linux only honours its LE bit on sigreturn. */
static void store_ucontext(const u64 *ctx, void *uc)
{
	if (!uc)
		return;
	u64 *regs = *(u64 **)((u8 *)uc + 168 + 56);
	if (!regs)
		return;
	for (int i = 0; i < 32; i++)
		regs[i] = ctx[6 + i];
	regs[32] = ctx[39];
	regs[36] = ctx[40];
	regs[35] = ctx[41];
	const u32 *w = (const u32 *)ctx;
	regs[38] = w[84];
	regs[37] = w[85];
}

/* Deliver a Linux signal to the AIX handler: AIX siginfo_t (64 bytes:
 * si_signo 0, si_errno 4, si_code 8, si_pid 12, si_uid 16, si_status 20,
 * si_addr 24). */
static void on_signal(int lsig, void *linfo, void *uc)
{
	int a = l2a(lsig);
	u64 h = a ? handler[a] : 0;
	if (h <= 1)
		return;
	i32 si[16] = {0};
	i32 *li = linfo;
	/* Hardware-fault signals (AIX SIGILL 4, SIGTRAP 5, SIGFPE 8, SIGBUS 10,
	 * SIGSEGV 11) carry a fault address and an AIX si_code. Only kernel-
	 * generated ones (Linux si_code > 0) are faults; kill/raise/tgkill
	 * (SI_USER 0, SI_TKILL/SI_QUEUE < 0) keep the sender fields. */
	int fault = (a == 4 || a == 5 || a == 8 || a == 10 || a == 11) && li[2] > 0;
	si[0] = a;
	si[1] = li[1]; /* si_errno */
	if (fault) {
		si[2] = fault_si_code(a, li[2]);
		/* The fault address (Linux _addr, a 64-bit word at linfo+16) goes
		 * to si_addr @24. It must NOT leak into the si_pid/si_uid slots
		 * (offsets 12/16) the way the old blind copy did. */
		u64 addr = *(u64 *)((char *)linfo + 16);
		si[6] = (i32)(addr >> 32); /* si_addr high half @24 (big-endian) */
		si[7] = (i32)addr;         /* si_addr low half  @28 */
	} else {
		si[2] = li[2]; /* si_code */
		si[3] = li[4]; /* pid */
		si[4] = li[5]; /* uid */
		si[5] = li[6]; /* status (SIGCHLD) */
		if (lsig == 17 && (li[2] == 2 || li[2] == 3)) /* CLD_KILLED/DUMPED: map signal */
			si[5] = l2a(li[6]);
	}
	u64 ctx[128] = {0};
	if (fault)
		fill_ucontext(ctx, uc); /* the ucontext describes the fault frame */
	if (hflags[a] & 2) /* SA_RESETHAND: the host already reset; keep readback in step */
		handler[a] = 0;
	((void (*)(long, long, long))h)(a, (long)si, (long)ctx);
	if (fault)
		store_ucontext(ctx, uc);
}

/* AIX sa_flags -> Linux */
static u64 flags_a2l(u64 f)
{
	u64 l = 0;
	if (f & 1) l |= 0x08000000;   /* SA_ONSTACK */
	if (f & 2) l |= 0x80000000;   /* SA_RESETHAND */
	if (f & 4) l |= 1;            /* SA_NOCLDSTOP */
	if (f & 8) l |= 0x10000000;   /* SA_RESTART */
	if (f & 0x200) l |= 0x40000000; /* SA_NODEFER */
	if (f & 0x400) l |= 2;        /* SA_NOCLDWAIT */
	return l;
}

/* _sigaction(sig, act, oact): AIX struct sigaction {handler @0, sigset_t
 * sa_mask @8 (32 bytes), int sa_flags @40}, 48 bytes. */
long k_sigaction(long sig, long act, long oact)
{
	int l = a2l(sig);
	if (sig <= 0 || sig > 64 || (!l && act)) {
		set_errno(22);
		return -1;
	}
	if (oact) {
		u8 *o = (u8 *)oact;
		memset(o, 0, 48);
		*(u64 *)o = handler[sig];
		*(u64 *)(o + 8) = hmask[sig];
		*(i32 *)(o + 40) = (i32)hflags[sig];
	}
	if (!act)
		return 0;
	u8 *a = (u8 *)act;
	u64 h = *(u64 *)a, f = *(u32 *)(a + 40);
	handler[sig] = h;
	hflags[sig] = f;
	hmask[sig] = *(u64 *)(a + 8);
	u64 lact[4] = {h <= 1 ? h : (u64)on_signal, (h <= 1 ? 0 : 4 /* SA_SIGINFO */) | flags_a2l(f),
		       0, set_a2l((u64 *)(a + 8))};
	/* SA_RESETHAND stays on the host action: the kernel then restores
	 * SIG_DFL on delivery, so a second fault takes the default action
	 * instead of reaching on_signal with no handler and re-faulting. */
	return kret(lsys4(SYS_rt_sigaction, l, lact, 0, 8));
}

long k_sigprocmask(long how, long set, long oset)
{
	u64 l = set ? set_a2l((u64 *)set) : 0, old = 0;
	long r = lsys4(SYS_rt_sigprocmask, how, set ? &l : 0, &old, 8);
	if (r < 0)
		return kret(r);
	if (oset)
		set_l2a(old, (u64 *)oset);
	return 0;
}

long k_kill(long pid, long sig)
{
	int l = sig ? a2l(sig) : 0;
	if (sig && !l) {
		set_errno(22);
		return -1;
	}
	return kret(lsys2(SYS_kill, pid, l));
}

/* incinterval(timerid, value, ovalue): AIX itimerstruc_t {it_interval,
 * it_value}, each {i64 tv_sec, i32 tv_nsec}. -> setitimer(ITIMER_REAL). */
#define SYS_setitimer 104
long k_incinterval(long id, long val, long oval)
{
	i64 nv[4] = {0}, ov[4] = {0};
	if (val) {
		u8 *v = (u8 *)val;
		nv[0] = *(i64 *)v;
		nv[1] = *(i32 *)(v + 8) / 1000;
		nv[2] = *(i64 *)(v + 16);
		nv[3] = *(i32 *)(v + 24) / 1000;
	}
	long r = lsys3(SYS_setitimer, 0, val ? nv : 0, ov);
	if (r < 0)
		return kret(r);
	if (oval) {
		u8 *o = (u8 *)oval;
		memset(o, 0, 32);
		*(i64 *)o = ov[0];
		*(i32 *)(o + 8) = (i32)(ov[1] * 1000);
		*(i64 *)(o + 16) = ov[2];
		*(i32 *)(o + 24) = (i32)(ov[3] * 1000);
	}
	return 0;
}

/* ---- processes ---- */
#define SYS_clone 120
#define SYS_setpgid 57
#define SYS_getpgid 132
#define SYS_setsid 66
long k_kfork(void) { return kret(lsys(SYS_clone, 17 /* SIGCHLD */, 0, 0, 0, 0, 0)); }
long k_setpgid(long pid, long pg) { return kret(lsys2(SYS_setpgid, pid, pg)); }
long k_getpgrp(void) { return lsys1(SYS_getpgid, 0); }
long k_setsid(void) { return kret(lsys0(SYS_setsid)); }

/* Wait status: same encoding, but signal numbers differ. */
static i32 status_l2a(i32 st)
{
	if ((st & 0x7f) && (st & 0x7f) != 0x7f) /* killed by signal */
		return (st & ~0x7f) | l2a(st & 0x7f);
	if ((st & 0xff) == 0x7f) /* stopped */
		return (st & ~0xff00) | l2a(st >> 8 & 0xff) << 8;
	return st;
}

/* kwaitpid(int *status, pid, options, rusage, ...): WNOHANG 1, WUNTRACED 2 */
long k_kwaitpid(long status, long pid, long options)
{
	i32 st = 0;
	long r = lsys4(SYS_wait4, pid, &st, options & 3, 0);
	if (r < 0)
		return kret(r);
	if (status)
		*(i32 *)status = status_l2a(st);
	return r;
}

/* execve: a 64-bit XCOFF program re-enters aixemu (via qemu-ppc64); other
 * files (Linux executables, scripts) are run by Linux directly. */
long k_execve(long path, long argv, long envp)
{
	u8 hdr[2] = {0, 0};
	path = xpath(path);
	long fd = lsys4(SYS_openat, AT_FDCWD, path, 0, 0);
	if (fd < 0)
		return kret(fd);
	lsys3(SYS_read, fd, hdr, 2);
	lsys1(SYS_close, fd);
	u16 magic = (u16)(hdr[0] << 8 | hdr[1]);
	if (magic == 0x01DF) {
		eprintf("aixemu: %s: 32-bit AIX programs are not supported yet\n", (char *)path);
		set_errno(8); /* ENOEXEC */
		return -1;
	}
	if (magic != 0x01F7)
		return kret(lsys3(SYS_execve, path, argv, envp));

	const char *qemu = getenv_host("AIXEMU_QEMU"), *loader = getenv_host("AIXEMU_LOADER");
	const char *lib = getenv_host("AIXEMU_LIB");
	if (!qemu || !loader || !lib) {
		eprintf("aixemu: exec of %s needs AIXEMU_QEMU/LOADER/LIB (use aixemu/aixemu)\n", (char *)path);
		set_errno(8);
		return -1;
	}
	char **av = (char **)argv;
	int n = 0;
	while (av && av[n])
		n++;
	char **nv = xalloc(sizeof(char *) * (n + 12));
	int k = 0;
	nv[k++] = (char *)qemu;
	nv[k++] = "-B";
	nv[k++] = "0x100000000000";
	nv[k++] = (char *)loader;
	nv[k++] = "--lib";
	nv[k++] = (char *)lib;
	nv[k++] = "--argv0";
	nv[k++] = n ? av[0] : (char *)path;
	nv[k++] = (char *)path;
	for (int i = 1; i < n; i++)
		nv[k++] = av[i];
	nv[k] = NULL;

	/* keep the AIXEMU_* settings even if the program built its own environment */
	char **ev = (char **)envp;
	int m = 0;
	while (ev && ev[m])
		m++;
	char **ne = xalloc(sizeof(char *) * (m + 8));
	int j = 0;
	for (int i = 0; i < m; i++)
		if (strncmp(ev[i], "AIXEMU_", 7))
			ne[j++] = ev[i];
	for (char **h = host_environ; h && *h; h++)
		if (!strncmp(*h, "AIXEMU_", 7))
			ne[j++] = *h;
	ne[j] = NULL;
	return kret(lsys3(SYS_execve, qemu, nv, ne));
}
