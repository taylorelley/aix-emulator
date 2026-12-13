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
int aix_errno_of(long linux_errno)
{
	/* VM observation (2026-12-09, vm-probe-evidence.md corrected entry):
	 * connect-to-closed-loopback-port returned errno 78 (ETIMEDOUT) twice
	 * on real AIX, where Linux returns ECONNREFUSED; provenance unresolved.
	 * The header mapping is kept: Linux ECONNREFUSED 111 -> AIX 79. */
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
static long usl_cb0(long, long, long, long);
static long usl_cb16(long, long, long, long);

/* The program's __rtinit table: the AIX loader's module initialisation
 * data (docs/abi/aixemu.md). -binitfini links record the static
 * constructors there (aixkit's -bcdtors emulation and AIX ld alike).
 * Layout, offsets 32-bit: +8 the init entry's offset from the table
 * (0: none), +0xC the fini entry's, +0x10 the function descriptor size
 * (16). An entry is {function descriptor address -- relocated at load,
 * name offset, flags}. */
static u64 rtinit_table(void)
{
	struct module *exe = module_exe();
	return exe ? module_symbol_addr(exe, "__rtinit") : 0;
}

/* Run one __rtinit entry through its function descriptor, as the AIX
 * loader does around main (init) and at exit (fini). off_field: 8 =
 * init, 0xC = fini. */
static void rtinit_run(u64 table, u32 off_field)
{
	u64 off = *(u32 *)(table + off_field);
	if (!off)
		return;
#if __SIZEOF_LONG__ == 8
	u64 desc = *(u64 *)(table + off);
#else
	u64 desc = *(u32 *)(table + off);	/* 32-bit: descriptor address is one word */
#endif
	if (!desc)
		return;
	if (trace)
		eprintf("[init] rtinit %s entry %lx\n", off_field == 8 ? "init" : "fini", desc);
	aixemu_call_desc(desc);
}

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

/* sysconfig / read_sysconfig: black-box shapes observed on the AIX 7.2 VM
 * (M4 ksysinfo record, Area 2). The VM record is the spec: commands 8, 11
 * and 14 succeed; the other observed commands fail with the listed AIX
 * errnos; read_sysconfig answers 22 for the all-null shape and 0 (buffer
 * untouched) for a buffer shape -- IBM libc's init calls
 * read_sysconfig(ptr, 14, 24, 0), which the buffer shape covers. Anything
 * unobserved answers -1/ENOSYS *(assumed)*. */
static long k_sysconfig(long cmd, long a1, long a2, long a3)
{
	(void)a1, (void)a2, (void)a3;
	static const int errnos[] = { /* VM: cmds 0..15 with null arguments */
		[0] = 22, [1] = 2,  [2] = 2,  [3] = 14, [4] = 22, [5] = 22,
		[6] = 19, [7] = 14,                    /* 8, 11, 14 -> 0 */
		[9] = 22, [10] = 22, [12] = 28, [13] = 14, [15] = 28,
	};
	if (cmd == 8 || cmd == 11 || cmd == 14)
		return 0;
	if ((u64)cmd < sizeof errnos / sizeof errnos[0] && errnos[cmd]) {
		set_errno(errnos[cmd]);
		return -1;
	}
	set_errno(109); /* ENOSYS: unobserved command *(assumed)* */
	return -1;
}

static long k_read_sysconfig(long buf, long n, long cmd, long arg)
{
	(void)n, (void)cmd, (void)arg;
	if (!buf && !n && !cmd && !arg)
		return 22; /* VM: (0,0,0,0) -> 22; errno untouched (AIX never
			    * clears errno on success, and the VM showed 0) */
	if (buf)
		return 0; /* VM: (buf,256,0,0) -> 0, buffer untouched; the
			   * observed buffer shape wrote nothing, so we do too.
			   * *(assumed)*: this generalizes that ONE observed shape
			   * to ANY buf != 0 -- deliberately diverging from the
			   * unobserved->ENOSYS default below, because IBM libc's
			   * init calls read_sysconfig(ptr, 14, 24, 0) and that
			   * call must stop being ENOSYS for the load path. */
	set_errno(109); /* ENOSYS: unobserved shape *(assumed)* */
	return -1;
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
	{"usl_cb+0", usl_cb0}, {"usl_cb+16", usl_cb16},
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
	{"sysconfig", k_sysconfig}, {"read_sysconfig", k_read_sysconfig},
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
	extern const struct kimpl aixemu_kimpls_sock[];
	for (const struct kimpl *k = aixemu_kimpls_sock; !sfn[i] && k->name; k++)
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
		static const char *const quiet[] = {"vmgetinfo", "sys_parm", "getdomainname", NULL};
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

/* Linux 4.17+: mmap fails with EEXIST instead of clobbering an existing
 * mapping. (The map flags shared with the rest of the loader live in sys.h;
 * this one is used only here.) */
#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

static void setup_millicode(void)
{
	/* AIX page 0: low memory is readable from 0x0 upward (M4 probe:
	 * reads at 0x0..0x1000000 succeed, 0xdead0000 faults); the millicode
	 * area holds traps except where a routine is provided. The window is
	 * mapped RWX as before. The extended window is tried with
	 * MAP_FIXED_NOREPLACE so an existing low mapping is never silently
	 * clobbered; on any failure fall back to the classic 128 KB page-0
	 * mapping, and die only if that fails too (as before). */
	static const u64 sizes[] = {0x2000000, 0x20000};
	long r = -1;
	for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
		r = lsys6(SYS_mmap, 0, sizes[i], PROT_READ | PROT_WRITE | PROT_EXEC,
			  MAP_PRIVATE | MAP_ANONYMOUS | (i ? MAP_FIXED : MAP_FIXED_NOREPLACE),
			  -1, 0);
		if (r == 0)
			break;
		if (i == 0)
			eprintf("aixemu: low-memory window %lx unreachable (%ld); using 128K page 0\n",
				sizes[0], r);
	}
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
	(void)block;
	if (trace)
		eprintf("[init] usl: terminate modules\n");
	u64 t = rtinit_table();
	if (t)
		rtinit_run(t, 0x0c); /* fini entry: static destructors */
	return 0;
}

/* Loader-block callback +0: the runtime module load. Shape observed under
 * IBM libc: (path, flags, ptr, block) -- e.g. dlopen("/tmp/.../libplug.a
 * (shr_64.o)", RTLD_NOW|RTLD_MEMBER) calls it with path=the spec, flags
 * 0x1010380 (L_LOADMEMBER 0x100 set), ptr=NULL. Contract (M2-observed, our
 * libc): return the module's data base on success, idempotent, errno
 * untouched. We map/relocate/bind/init the XCOFF module via the load-time
 * machinery (xcoff.c load_module) and return its data base. */
static long usl_cb0(long path, long flags, long ptr, long block)
{
	(void)flags, (void)ptr, (void)block;
	struct module *m = load_module((const char *)path, 0);
	if (!m) {
		set_errno(2); /* ENOENT: cannot load */
		return -1;
	}
	if (trace)
		eprintf("[usl] cb+0 loaded %s: data base %lx\n", (const char *)path,
			(u64)module_data_base(m));
	return (long)module_data_base(m);
}

/* Loader-block callback +16: dlopen's first callback, shape (cmd, buf, n, block).
 * Observed cmd=2 with a 4096-byte buffer. CONTRACT (identified by iteration):
 * a check/query -- returning 0 lets dlopen proceed to the load callback (+0).
 * Filling the buffer with ld_info records makes IBM libc fault (it is not a
 * loadquery output buffer here -- M2's "not loadquery" ruling holds), so we
 * leave it untouched and return 0. */
static long usl_cb16(long cmd, long buf, long n, long block)
{
	(void)cmd, (void)buf, (void)n, (void)block;
	return 0;
}

/* Loader-block callbacks +24, +72, +104 (and the rest of the 15-entry table)
 * are NOT implemented: their contracts could not be identified within this
 * task. Observed under IBM libc (shlib dlopen): after +0 loads, libc calls
 * +72(data_base, 0x200, ...), re-calls +16, then runs a +104 loop with a
 * DOUBLING second argument (8000, 16000, ... -> overflow) interleaved with
 * __libc_sbrk, ending in ENOMEM ("Not enough space") -- the shape of a
 * loadquery(L_GETINFO) buffer-retry, but the loop is not gated by +104's
 * return value or buffer contents, so dlopen does not complete. These stay
 * as unimplemented stubs (ENOSYS); see the task report for the evidence and
 * the hypothesis list. */

/* _system_configuration: the nonzero words observed on the AIX 7.2 VM (the
 * M4 ksysinfo record; values verbatim from the VM dump). Static defaults per
 * the plan ruling: which of these words IBM libc actually reads is not
 * established, and AIX-shaped values beat zeros. The clock-derived fields
 * are computed below and override the table. */
static const struct { int off; u64 val; } syscfg_words[] = {
	{0, 0x200010000UL}, {8, 0x30800000000040UL}, {16, 0x400000001UL},
	{24, 0x800000008000UL}, {40, 0x8000000080UL}, {48, 0x8000000080UL},
	{96, 0x200000000UL}, /* rtc_type@+96 = 2 (high half); same as computed */
	{104, 0x3UL},
	{112, 0xa0000007dUL}, /* Xint@+116 in the low half; computed below */
	{120, 0x4000000017UL}, /* Xfrac@+120 in the high half; computed below */
	{128, 0x100000000UL}, {136, 0x100000020UL}, {144, 0x400000004UL},
	{152, 0x100000000UL}, {160, 0x190UL}, {168, 0x190UL},
	{176, 0xffffffffffffffffUL}, {184, 0x6400000000UL}, {192, 0x300000004UL},
	{200, 0x100000002UL}, {208, 0x10000000UL}, {216, 0x3000000UL},
	{224, 0x100000000UL}, {232, 0x4d020000000000UL}, {248, 0x100000000UL},
};

/* Time: AIX libc reads the clock without a system call, as
 * (mftb + _system_TB_config.offset) * Xint / Xfrac nanoseconds, with
 * _system_configuration.rtc_type (+96) = 2 (time base), Xint at +116 and Xfrac
 * at +120. Under qemu-ppc64, mftb is the host monotonic clock in ns, so
 * Xint = Xfrac = 1 and the offset is realtime - monotonic. The rest of
 * _system_configuration is the VM-observed static table above;
 * _system_TB_config[1] is nonzero on the VM (0x6b18ff7e) -- what it encodes
 * was not identified *(assumed)*, so the observed value is copied as a
 * static nonzero of matching shape. */
static void setup_clock(void)
{
	struct { i64 s, ns; } rt, mono;
	lsys2(SYS_clock_gettime, 0, &rt);
	lsys2(SYS_clock_gettime, 1, &mono);
	u8 *cfg = (u8 *)data_for("_system_configuration");
	for (size_t i = 0; i < sizeof syscfg_words / sizeof syscfg_words[0]; i++)
		*(u64 *)(cfg + syscfg_words[i].off) = syscfg_words[i].val;
	*(i32 *)(cfg + 96) = 2;  /* rtc_type: time base */
	*(i32 *)(cfg + 116) = 1; /* Xint: qemu-ppc64 mftb is already ns */
	*(i32 *)(cfg + 120) = 1; /* Xfrac */
	u64 *tb = (u64 *)data_for("_system_TB_config");
	tb[0] = (u64)((rt.s - mono.s) * 1000000000L + (rt.ns - mono.ns));
	tb[1] = 0x6b18ff7eUL; /* VM-observed nonzero; meaning *(assumed)* */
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
 * module initialisation: the program's __rtinit init entry (static
 * constructors, docs/abi/aixemu.md) before main. */
typedef long fn1(long);
static long usl_exec_init_mods(long ctx, long n_pthreads, long mod_init, long hook, long crt0_data)
{
	(void)ctx, (void)n_pthreads, (void)hook, (void)crt0_data;
	if (trace)
		eprintf("[init] __mod_init(4), __mod_init(5)\n");
	((fn1 *)mod_init)(4);
	((fn1 *)mod_init)(5);
	u64 t = rtinit_table();
	if (t)
		rtinit_run(t, 0x08);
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
