/* aixemu: the AIX kernel interface, implemented on Linux.
 *
 * AIX libraries do not trap into the kernel with system-call numbers: they
 * import kernel functions and data from /unix by name, and the AIX loader
 * binds them. Here every such function import is bound to a stub descriptor
 * that enters aixemu_kcall() (start.S) with the call's index, so each call is
 * dispatched to the implementation below -- or reported by name if there is
 * none. Kernel data (errno, environ, ...) is storage owned by the loader.
 * Kernel millicode at fixed low addresses (___memmove64 at 0xf400, ...) is
 * provided by small trampolines into C.
 *
 * AIX interface values (errno numbers, flags) are measured facts from
 * sysroot/abi/macros.facts. */
#include "sys.h"

int trace;
static int strict;

/* ---------------------------------------------------------------- errno */
static int aix_errno_of(long linux_errno)
{
	static const u8 map[][2] = {
		{35, 45}, {36, 86}, {37, 49}, {38, 109}, {39, 17}, {40, 85}, {42, 35}, {43, 36},
		{61, 122}, {62, 119}, {71, 121}, {75, 127}, {84, 116}, {88, 57}, {89, 58}, {90, 59},
		{91, 60}, {92, 61}, {93, 62}, {94, 63}, {95, 64}, {96, 65}, {97, 66}, {98, 67},
		{99, 68}, {100, 69}, {101, 70}, {102, 71}, {103, 72}, {104, 73}, {105, 74},
		{106, 75}, {107, 76}, {108, 77}, {110, 78}, {111, 79}, {112, 80}, {113, 81},
		{114, 56}, {115, 55}, {116, 52}, {122, 88}, {125, 117},
	};
	if (linux_errno >= 1 && linux_errno <= 34)
		return (int)linux_errno; /* identical on AIX */
	for (size_t i = 0; i < sizeof map / sizeof map[0]; i++)
		if (map[i][0] == linux_errno)
			return map[i][1];
	return 22; /* EINVAL */
}

/* ---------------------------------------------------------------- kernel data */
struct kdata {
	const char *name;
	u64 *addr;
};
/* The AIX exec context passed in r18 (see docs/abi/aixemu.md). Kernel data
 * lives inside it: errno at +272, errnop at +280 (-> errno), and at +288 the
 * user-space loader's per-process block, which libc reaches as
 * *(&_errno + 16). */
u64 exec_ctx[64];
#define kd_errno (&exec_ctx[34])
#define kd_errnop (exec_ctx[35])
static u64 kd_environ;
static struct kdata kdata[64] = {
	{"errno", &exec_ctx[34]}, {"_errno", &exec_ctx[34]}, {"errnop", &exec_ctx[35]},
	{"_errnop", &exec_ctx[35]}, {"environ", &kd_environ}, {"_environ", &kd_environ},
};
static int nkdata = 6;

int **aixemu_thread_errnop(void); /* ext.c: this thread's, if not the main one */
void set_errno(int e)
{
	int **tp = aixemu_thread_errnop();
	if (tp) {
		if (*tp)
			**tp = e;
		return;
	}
	int *p = kd_errnop ? (int *)kd_errnop : (int *)kd_errno;
	*p = e;
}

/* Linux result -> AIX convention: -1 with errno on failure. */
long kret(long r)
{
	if (r < 0 && r > -4096) {
		set_errno(aix_errno_of(-r));
		return -1;
	}
	return r;
}

static u64 data_for(const char *name)
{
	for (int i = 0; i < nkdata; i++)
		if (!strcmp(kdata[i].name, name))
			return (u64)kdata[i].addr;
	if (nkdata == (int)(sizeof kdata / sizeof kdata[0]))
		die("too many kernel data imports");
	u64 *p = xalloc(4096);
	memset(p, 0, 4096);
	kdata[nkdata].name = name;
	kdata[nkdata].addr = p;
	nkdata++;
	if (trace)
		eprintf("[load] kernel data %s (zeroed)\n", name);
	return (u64)p;
}

/* ---------------------------------------------------------------- kernel calls */
typedef long kfn(long, long, long, long, long, long, long, long);

static u64 brk_start, brk_cur, brk_mapped;

static long k_kwrite(long fd, long buf, long n) { return kret(lsys3(SYS_write, fd, buf, n)); }
static long k_kread(long fd, long buf, long n) { return kret(lsys3(SYS_read, fd, buf, n)); }
static long k_exit(long status) { lsys1(SYS_exit_group, status & 0xff); return 0; }
static long k_getpid(void) { return lsys0(SYS_getpid); }
static long k_getppid(void) { return lsys0(SYS_getppid); }

static long grow_brk(u64 want)
{
	if (want > brk_mapped) {
		u64 top = (want + 0xffff) & ~0xffffUL;
		map_anon(brk_mapped, top - brk_mapped, PROT_READ | PROT_WRITE);
		brk_mapped = top;
	}
	brk_cur = want;
	return 0;
}

static long k_sbrk(long incr)
{
	u64 old = brk_cur;
	if (incr > 0)
		grow_brk(brk_cur + incr);
	else
		brk_cur += incr;
	return (long)old;
}

static long k_brk(long addr)
{
	if ((u64)addr < brk_start) {
		set_errno(12);
		return -1;
	}
	return grow_brk(addr);
}

static long usl_term_mods(long block);

/* getuidx/getgidx(which): AIX ID_EFFECTIVE 1, ID_REAL 2, ID_SAVED 4, ID_LOGIN 8 */
static long k_getuidx(long which) { return lsys0(which == 1 ? SYS_geteuid : SYS_getuid); }
static long k_getgidx(long which) { return lsys0(which == 1 ? SYS_getegid : SYS_getgid); }

/* kioctl(fd, cmd, arg, ext): AIX ioctl numbers differ from Linux's. */
#define AIX_TXISATTY 0x5800 /* ('X'<<8): 0 if fd is a terminal */
#define LNX_TCGETS 0x402c7413 /* powerpc _IOR('t', 19, struct termios) */
static long k_kioctl(long fd, long cmd, long arg, long ext)
{
	u8 tio[64];
	switch (cmd) {
	case AIX_TXISATTY:
		return kret(lsys3(SYS_ioctl, fd, LNX_TCGETS, tio) < 0 ? -25 /* ENOTTY */ : 0);
	default:
		if (trace)
			eprintf("[k] kioctl: unhandled request %lx on fd %ld\n", cmd, fd);
		set_errno(25); /* ENOTTY */
		return -1;
	}
}

struct kimpl {
	const char *name;
	void *fn;
};
#define FS(n) long k_##n();
FS(kopen) FS(kopenx) FS(kopenxat) FS(close) FS(kfcntl) FS(statx) FS(statxat) FS(fstatx)
FS(getdirent) FS(access) FS(accessx) FS(faccessat) FS(readlink) FS(chdir) FS(umask) FS(unlink)
FS(lseek) FS(klseek) FS(sigaction) FS(sigprocmask) FS(kill) FS(incinterval)
FS(socketpair) FS(setuidx) FS(setgidx) FS(getgroups) FS(chmod) FS(fchmod) FS(chown) FS(lchown) FS(fchown) FS(kftruncate) FS(ftruncate) FS(truncate) FS(fsync) FS(fchdir) FS(link) FS(symlink) FS(creat)
FS(shutdown) FS(kfork) FS(setpgid) FS(getpgrp) FS(setsid) FS(kwaitpid) FS(execve) FS(rmdir) FS(mkdir) FS(rename) FS(kwritev) FS(kreadv) FS(kpread) FS(kpwrite) FS(pipe) FS(uname)
#undef FS
static const struct kimpl kimpls[] = {
	{"kwrite", k_kwrite}, {"kread", k_kread}, {"_exit", k_exit}, {"getpid", k_getpid},
	{"_getpid", k_getpid}, {"getppid", k_getppid}, {"_getppid", k_getppid}, {"sbrk", k_sbrk},
	{"brk", k_brk}, {"__libc_sbrk", k_sbrk}, {"usl_cb+80", usl_term_mods},
	{"getuidx", k_getuidx}, {"getgidx", k_getgidx}, {"kioctl", k_kioctl},
	{"kopen", k_kopen}, {"kopenx", k_kopenx}, {"kopenxat", k_kopenxat}, {"close", k_close},
	{"kfcntl", k_kfcntl}, {"statx", k_statx}, {"statxat", k_statxat}, {"fstatx", k_fstatx},
	{"getdirent", k_getdirent}, {"getdirent64", k_getdirent}, {"access", k_access},
	{"accessx", k_accessx}, {"faccessat", k_faccessat}, {"readlink", k_readlink},
	{"chdir", k_chdir}, {"umask", k_umask}, {"unlink", k_unlink}, {"rmdir", k_rmdir},
	{"mkdir", k_mkdir}, {"rename", k_rename}, {"kwritev", k_kwritev}, {"kreadv", k_kreadv},
	{"kpread", k_kpread}, {"kpwrite", k_kpwrite}, {"pipe", k_pipe}, {"uname", k_uname},
	{"lseek", k_lseek}, {"klseek", k_klseek}, {"_sigaction", k_sigaction},
	{"sigprocmask", k_sigprocmask}, {"kill", k_kill}, {"incinterval", k_incinterval},
	{"kfork", k_kfork}, {"_setpgid", k_setpgid}, {"_getpgrp", k_getpgrp}, {"_setsid", k_setsid},
	{"socketpair", k_socketpair}, {"setuidx", k_setuidx}, {"setgidx", k_setgidx}, {"getgroups", k_getgroups}, {"chmod", k_chmod}, {"fchmod", k_fchmod}, {"chown", k_chown}, {"lchown", k_lchown}, {"fchown", k_fchown}, {"kftruncate", k_kftruncate}, {"ftruncate", k_ftruncate}, {"truncate", k_truncate}, {"fsync", k_fsync}, {"fchdir", k_fchdir}, {"link", k_link}, {"symlink", k_symlink}, {"creat", k_creat},
	{"shutdown", k_shutdown},
	{"kwaitpid", k_kwaitpid}, {"kwaitpid64", k_kwaitpid}, {"execve", k_execve},
};

/* ---------------------------------------------------------------- stubs */
#define MAXK 2048
/* The guest calls each /unix function import through a function descriptor
 * {fn, toc, env} the loader supplies, and the stub reads its index back out
 * of sinfo. Both are read at the *guest's* word width, which equals this
 * loader's (a 64-bit loader runs 64-bit guests, a 32-bit loader 32-bit
 * guests). u64 is 8 bytes at both widths, so a 32-bit guest would read the
 * high (zero) half of a big-endian u64 as the descriptor's first field; the
 * host word (unsigned long: 8 bytes at 64-bit -- identical to u64 there --
 * 4 at 32-bit) is the correct width on both. */
struct stubinfo {
	unsigned long idx, toc;
};
static struct stubinfo sinfo[MAXK];
static unsigned long sdesc[MAXK][3];
static const char *snames[MAXK];
static void *sfn[MAXK];
static u64 scount[MAXK];
static int nstubs;
extern char aixemu_kstub_code[];

static u64 loader_toc(void)
{
	u64 r2;
	__asm__("mr %0,2" : "=r"(r2));
	return r2;
}

static u64 stub_for(const char *name)
{
	for (int i = 0; i < nstubs; i++)
		if (!strcmp(snames[i], name))
			return (u64)sdesc[i];
	if (nstubs == MAXK)
		die("too many kernel imports");
	int i = nstubs++;
	snames[i] = name;
	sinfo[i].idx = i;
	sinfo[i].toc = loader_toc();
	sdesc[i][0] = (unsigned long)aixemu_kstub_code;
	sdesc[i][1] = (unsigned long)&sinfo[i];
	sdesc[i][2] = 0;
	for (size_t k = 0; k < sizeof kimpls / sizeof kimpls[0]; k++)
		if (!strcmp(kimpls[k].name, name))
			sfn[i] = kimpls[k].fn;
	extern const struct kimpl aixemu_kimpls_ext[];
	for (const struct kimpl *k = aixemu_kimpls_ext; !sfn[i] && k->name; k++)
		if (!strcmp(k->name, name))
			sfn[i] = k->fn;
	return (u64)sdesc[i];
}

long aixemu_kcall(long a0, long a1, long a2, long a3, long a4, long a5, long a6, long a7, long i)
{
	scount[i]++;
	if (!sfn[i]) {
		/* Informational queries libc tolerates failing are reported only when
		 * tracing; anything else once per name. */
		static const char *const quiet[] = {"read_sysconfig", "vmgetinfo", "sys_parm", "sysconfig",
						    "getdomainname", NULL};
		int q = 0;
		for (int k = 0; quiet[k]; k++)
			q |= !strcmp(snames[i], quiet[k]);
		if (trace || (!q && scount[i] == 1))
			eprintf("aixemu: unimplemented AIX kernel call %s(%lx, %lx, %lx, %lx)\n", snames[i], a0, a1, a2, a3);
		if (strict)
			die("stopping (AIXEMU_STRICT)");
		set_errno(109); /* ENOSYS */
		return -1;
	}
	long r = ((kfn *)sfn[i])(a0, a1, a2, a3, a4, a5, a6, a7);
	if (trace)
		eprintf("[k] %s(%lx, %lx, %lx, %lx) = %lx\n", snames[i], a0, a1, a2, a3, r);
	return r;
}

/* ---------------------------------------------------------------- millicode */
/* Kernel millicode, entered by absolute branch (bla) with the caller's TOC:
 * these must not touch the TOC (no globals, no calls). */
static void *mc_memmove(void *d, const void *s, size_t n)
{
	u8 *a = d;
	const u8 *b = s;
	if (a < b || a >= b + n)
		for (size_t i = 0; i < n; i++)
			a[i] = b[i];
	else
		while (n--)
			a[n] = b[n];
	return d;
}
static void *mc_memset(void *d, int c, size_t n)
{
	u8 *a = d;
	for (size_t i = 0; i < n; i++)
		a[i] = (u8)c;
	return d;
}
static size_t mc_strlen(const char *s)
{
	size_t n = 0;
	while (s[n])
		n++;
	return n;
}
static int mc_strcmp(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return (u8)*a - (u8)*b;
}
static int mc_memcmp(const void *x, const void *y, size_t n)
{
	const u8 *a = x, *b = y;
	for (; n; n--, a++, b++)
		if (*a != *b)
			return *a - *b;
	return 0;
}
static char *mc_strcpy(char *d, const char *s)
{
	char *r = d;
	while ((*d++ = *s++))
		;
	return r;
}
static void *mc_memccpy(void *d, const void *s, int c, size_t n)
{
	u8 *a = d;
	const u8 *b = s;
	for (size_t i = 0; i < n; i++)
		if ((a[i] = b[i]) == (u8)c)
			return a + i + 1;
	return NULL;
}
static char *mc_strstr(const char *h, const char *n)
{
	if (!*n)
		return (char *)h;
	for (; *h; h++) {
		const char *p = h, *q = n;
		while (*p && *p == *q)
			p++, q++;
		if (!*q)
			return (char *)h;
	}
	return NULL;
}

#if __SIZEOF_LONG__ == 8
static void put_jump(u32 *at, void *fn)
{
	u64 e = ((u64 *)fn)[0]; /* code entry from the ELFv1 descriptor */
	at[0] = 0x3d800000 | (u32)(e >> 48 & 0xffff); /* lis r12,e@highest */
	at[1] = 0x618c0000 | (u32)(e >> 32 & 0xffff); /* ori r12,r12,e@higher */
	at[2] = 0x798c07c6;                            /* rldicr r12,r12,32,31 */
	at[3] = 0x658c0000 | (u32)(e >> 16 & 0xffff); /* oris r12,r12,e@h */
	at[4] = 0x618c0000 | (u32)(e & 0xffff);       /* ori r12,r12,e@l */
	at[5] = 0x7d8903a6;                            /* mtctr r12 */
	at[6] = 0x4e800420;                            /* bctr */
}
#else
/* 32-bit: the loader's C functions are plain (no ELFv1 descriptor), so the
 * trampoline loads the 32-bit code address directly: lis/ori r12, mtctr, bctr.
 * It does not touch r2 (the guest's TOC, which the millicode call expects
 * preserved). */
static void put_jump(u32 *at, void *fn)
{
	u32 e = (u32)(size_t)fn;
	at[0] = 0x3d800000 | (e >> 16 & 0xffff); /* lis  r12,e@highest */
	at[1] = 0x618c0000 | (e & 0xffff);       /* ori  r12,r12,e@lower */
	at[2] = 0x7d8903a6;                      /* mtctr r12 */
	at[3] = 0x4e800420;                      /* bctr */
}
#endif

static void setup_millicode(void)
{
	/* Page 0 is readable (zeros) on AIX; the millicode area holds traps
	 * except where a routine is provided. */
	long r = lsys6(SYS_mmap, 0, 0x20000, PROT_READ | PROT_WRITE | PROT_EXEC,
		       MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
	if (r != 0)
		die("cannot map page 0 (run under qemu-ppc64 with -B, see aixemu/aixemu): %ld", r);
	u8 *low = (u8 *)r;
	__asm__("" : "+r"(low)); /* address 0: keep the compiler from treating it as NULL */
	u32 *w = (u32 *)low;
	for (u64 a = 0x8000; a < 0x12000; a += 4)
		w[a / 4] = 0x7fe00008; /* trap */
#if __SIZEOF_LONG__ == 8
	static const struct {
		u32 addr;
		void *fn;
	} jumps[] = {
		{0xd200, mc_memcmp}, {0xd600, mc_strstr}, {0xda00, mc_memccpy}, {0xde00, mc_strcmp},
		{0xe808, mc_memset}, {0xee00, mc_strlen}, {0xf400, mc_memmove}, {0xfe00, mc_strcpy},
	};
	const u32 bzero = 0xe800; /* ___bzero64: 8 bytes before ___memset64 */
	static const u32 noops[] = {0x8000, 0x8780, 0x8980, 0x8a00};
#else
	/* 32-bit kernel millicode -- the XO absolute addresses measured from the
	 * 32-bit libc.a(shr.o) export list (sysroot/libs/libc.a/shr.o.exports). */
	static const struct {
		u32 addr;
		void *fn;
	} jumps[] = {
		{0xd000, mc_memcmp}, {0xd400, mc_strstr}, {0xd800, mc_memccpy}, {0xdc00, mc_strcmp},
		{0xe008, mc_memset}, {0xe600, mc_strlen}, {0xf000, mc_memmove}, {0xfc00, mc_strcpy},
	};
	const u32 bzero = 0xe000; /* ___bzero: 8 bytes before ___memset */
	static const u32 noops[] = {0x8000, 0x8800, 0x8980, 0x8a00};
#endif
	for (size_t i = 0; i < sizeof jumps / sizeof jumps[0]; i++)
		put_jump(&w[jumps[i].addr / 4], jumps[i].fn);
	w[bzero / 4] = 0x7c852378; /* ___bzero: mr r5,r4 */
	w[bzero / 4 + 1] = 0x38800000; /*         li r4,0; falls into ___memset */
	for (size_t i = 0; i < sizeof noops / sizeof noops[0]; i++) {
		w[noops[i] / 4] = 0x38600000;     /* li r3,0 */
		w[noops[i] / 4 + 1] = 0x4e800020; /* blr */
	}
}

/* ---------------------------------------------------------------- loader API */
u64 kernel_resolve(const char *name, int cls, u64 value)
{
	switch (cls) {
	case 7: /* XMC_XO: absolute address (millicode) */
		return value;
	case 8: case 10: case 17: case 18: /* SV, DS, SV64, SV3264: functions */
		return stub_for(name);
	default: /* UA, RW, ...: data */
		return data_for(name);
	}
}

void kernel_setup(void)
{
	const char *t = getenv_host("AIXEMU_TRACE");
	trace = t && *t && *t != '0';
	const char *s = getenv_host("AIXEMU_STRICT");
	strict = s && *s && *s != '0';
	setup_millicode();
}

/* User-space loader block (exec_ctx[36]): +8 -> table of loader callback
 * descriptors that libc calls (+80: module termination, from exit()); the
 * byte at +21 is the block's version. Unknown callbacks report by name. */
static u64 usl_block[64];
static u64 usl_callbacks[32];

static long usl_term_mods(long block)
{
	if (trace)
		eprintf("[init] usl: terminate modules\n");
	return 0;
}

/* Time: AIX libc reads the clock without a system call, as
 * (mftb + _system_TB_config.offset) * Xint / Xfrac nanoseconds, with
 * _system_configuration.rtc_type (+96) = 2 (time base), Xint at +116 and Xfrac
 * at +120. Under qemu-ppc64, mftb is the host monotonic clock in ns, so
 * Xint = Xfrac = 1 and the offset is realtime - monotonic. */
static void setup_clock(void)
{
	struct { i64 s, ns; } rt, mono;
	lsys2(SYS_clock_gettime, 0, &rt);
	lsys2(SYS_clock_gettime, 1, &mono);
	u8 *cfg = (u8 *)data_for("_system_configuration");
	*(i32 *)(cfg + 96) = 2;
	*(i32 *)(cfg + 116) = 1;
	*(i32 *)(cfg + 120) = 1;
	*(i64 *)data_for("_system_TB_config") = (rt.s - mono.s) * 1000000000L + (rt.ns - mono.ns);
}

void kernel_start(long argc, char **argv, char **envp, u64 data_end)
{
	kd_environ = (u64)envp;
	exec_ctx[3] = argc;
	exec_ctx[4] = (u64)argv;
	exec_ctx[5] = (u64)envp;
	exec_ctx[33] = (u64)envp;
	exec_ctx[35] = (u64)&exec_ctx[34];
	exec_ctx[36] = (u64)usl_block;
	usl_block[1] = (u64)usl_callbacks;
	*(u32 *)((u8 *)usl_block + 20) = 0x00040002;
	for (int k = 0; k < 32; k++) {
		char *name = xalloc(16);
		snprintf_s(name, 16, "usl_cb+%d", k * 8);
		usl_callbacks[k] = stub_for(name);
	}
	brk_start = brk_cur = brk_mapped = (data_end + 0xffff) & ~0xffffUL;
	setup_clock();
}

/* The r19 routine (AIX: usl_exec_init_mods in the user-space loader): crt0
 * calls it with (r18 context, &__n_pthreads, &__mod_init, malloc hook,
 * &crt0_data). On AIX it first calls libc's __mod_init(4) and (5), then runs
 * module initialisation. */
typedef long fn1(long);
static long usl_exec_init_mods(long ctx, long n_pthreads, long mod_init, long hook, long crt0_data)
{
	(void)ctx, (void)n_pthreads, (void)hook, (void)crt0_data;
	if (trace)
		eprintf("[init] __mod_init(4), __mod_init(5)\n");
	((fn1 *)mod_init)(4);
	((fn1 *)mod_init)(5);
	return 0;
}

u64 kernel_init_routine(void)
{
	return (u64)usl_exec_init_mods;
}

void kernel_report(void)
{
	if (!trace)
		return;
	eprintf("[k] call counts:");
	for (int i = 0; i < nstubs; i++)
		if (scount[i])
			eprintf(" %s=%ld", snames[i], scount[i]);
	eprintf("\n");
}
