/* aixemu: more AIX kernel calls (memory, polling, time, limits, *at calls,
 * signal state), needed by aixlibc and by IBM's libc paths.
 * AIX values are measured facts (sysroot/abi/macros.facts); contracts in
 * docs/abi/aixemu.md and docs/abi/aixlibc.md. */
#include "sys.h"

long kret(long r);
long xpath(long path);
void set_errno(int e);
long dirfd_to_linux(long fd);
const char *aixemu_nodename(void); /* fs.c: guest host name policy */

struct kimpl {
	const char *name;
	void *fn;
};

#define SYS_munmap_ 91
#define SYS_mprotect_ 125
#define SYS_msync_ 144
#define SYS_madvise_ 205
#define SYS_poll_ 167
#define SYS_select_ 142
#define SYS_nanosleep_ 162
#define SYS_sched_yield_ 158
#define SYS_times_ 43
#define SYS_prlimit64_ 325
#define SYS_getpgid_ 132
#define SYS_getsid_ 147
#define SYS_rt_sigsuspend_ 178
#define SYS_rt_sigpending_ 175
#define SYS_sigaltstack_ 185
#define SYS_gettid_ 207
#define SYS_utimensat_ 304
#define SYS_mkdirat_ 287
#define SYS_unlinkat_ 292
#define SYS_renameat_ 293
#define SYS_linkat_ 294
#define SYS_symlinkat_ 295
#define SYS_readlinkat_ 296
#define SYS_fchmodat_ 297
#define SYS_fchownat_ 289
#define SYS_setgroups_ 81
#define SYS_sync_ 36

/* ---- memory: AIX MAP_SHARED 1, MAP_PRIVATE 2, MAP_ANONYMOUS 0x10,
 * MAP_FIXED 0x100; PROT_* and MS_* bits as measured. */
static long k_mmap(long addr, long len, long prot, long flags, long fd, long off)
{
	long lf = (flags & 3) | (flags & 0x10 ? 0x20 : 0) | (flags & 0x100 ? 0x10 : 0);
	long r = lsys6(SYS_mmap, addr, len, prot & 7, lf, flags & 0x10 ? -1 : fd, off);
	return r < 0 && r > -4096 ? kret(r) : r;
}
static long k_munmap(long a, long n) { return kret(lsys2(SYS_munmap_, a, n)); }
static long k_mprotect(long a, long n, long p) { return kret(lsys3(SYS_mprotect_, a, n, p & 7)); }
static long k_madvise(long a, long n, long adv) { return 0; }
static long k_msync(long a, long n, long f)
{
	/* AIX MS_ASYNC 0x10, MS_SYNC 0x20, MS_INVALIDATE 0x40 -> Linux 1, 4, 2 */
	long lf = (f & 0x10 ? 1 : 0) | (f & 0x20 ? 4 : 0) | (f & 0x40 ? 2 : 0);
	return kret(lsys3(SYS_msync_, a, n, lf));
}

/* ---- poll/select: struct pollfd is the same; event bits differ.
 * AIX POLLIN 1, POLLOUT 2, POLLPRI 4, POLLRDNORM 0x10, POLLRDBAND 0x20,
 * POLLWRBAND 0x40, POLLHUP 0x2000, POLLERR 0x4000, POLLNVAL 0x8000. */
static const u16 pev[][2] = {
	{1, 1}, {2, 4}, {4, 2}, {0x10, 0x40}, {0x20, 0x80}, {0x40, 0x200},
	{0x2000, 0x10}, {0x4000, 8}, {0x8000, 0x20},
};
static u16 ev_map(u16 v, int to_linux)
{
	u16 r = 0;
	for (size_t i = 0; i < sizeof pev / sizeof pev[0]; i++)
		if (v & pev[i][!to_linux])
			r |= pev[i][to_linux];
	return r;
}

/* _poll(fds, nfds, timeout_ms): nfds's high 16 bits count message queues
 * (unsupported). */
static long k_poll(long fds, long n, long timeout)
{
	struct pfd { i32 fd; i16 ev, rev; } *p = (void *)fds;
	long nf = n & 0xffff;
	for (long i = 0; i < nf; i++)
		p[i].ev = ev_map(p[i].ev, 1);
	struct { i64 s, ns; } ts = {timeout / 1000, (timeout % 1000) * 1000000};
	long r = lsys(281 /* ppoll */, fds, nf, timeout < 0 ? 0 : (long)&ts, 0, 8, 0);
	for (long i = 0; i < nf; i++) {
		p[i].ev = ev_map(p[i].ev, 0);
		p[i].rev = ev_map(p[i].rev, 0);
	}
	return kret(r);
}

/* _select(nfds, r, w, e, struct timeval *): AIX timeval is {i64 s; i32 us}. */
static long k_select(long n, long r, long w, long e, long tv)
{
	struct { i64 s, us; } lt;
	if (tv) {
		lt.s = *(i64 *)tv;
		lt.us = *(i32 *)(tv + 8);
	}
	long res = lsys(SYS_select_, n & 0xffff, r, w, e, tv ? (long)&lt : 0, 0);
	if (tv && res >= 0) {
		*(i64 *)tv = lt.s;
		*(i32 *)(tv + 8) = (i32)lt.us;
	}
	return kret(res);
}

/* _nsleep(timestruc_t *req, timestruc_t *rem): see ts_sec in sys.h. */
static long k_nsleep(long req, long rem)
{
	struct { long s, ns; } a = {(long)ts_sec((u8 *)req), ts_nsec((u8 *)req)}, b = {0, 0};
	long r = lsys2(SYS_nanosleep_, &a, &b);
	if (rem)
		ts_put((u8 *)rem, b.s, (i32)b.ns);
	return kret(r);
}

static long k_yield(void) { lsys0(SYS_sched_yield_); return 0; }
static long k_times(long buf) { return kret(lsys1(SYS_times_, buf)); }

/* get/setrlimit64(res, struct rlimit64 {u64 cur, max}): AIX RLIMIT_AS 6,
 * NOFILE 7, MEMLOCK 8, NPROC 9; infinity 0x7fff...ffff. */
static int rl_a2l(long r)
{
	static const signed char t[] = {0, 1, 2, 3, 4, 5, 9, 7, 8, 6};
	return r >= 0 && r < 10 ? t[r] : -1;
}
static long k_getrlimit64(long res, long buf)
{
	int l = rl_a2l(res);
	if (l < 0) { set_errno(22); return -1; }
	u64 v[2];
	long r = lsys4(SYS_prlimit64_, 0, l, 0, v);
	if (r < 0) return kret(r);
	for (int i = 0; i < 2; i++)
		((u64 *)buf)[i] = v[i] == ~0UL ? 0x7fffffffffffffffUL : v[i];
	return 0;
}
static long k_setrlimit64(long res, long buf)
{
	int l = rl_a2l(res);
	if (l < 0) { set_errno(22); return -1; }
	u64 v[2];
	for (int i = 0; i < 2; i++) {
		v[i] = ((u64 *)buf)[i];
		if (v[i] == 0x7fffffffffffffffUL) v[i] = ~0UL;
	}
	return kret(lsys4(SYS_prlimit64_, 0, l, v, 0));
}

/* Guest host name policy (fs.c aixemu_nodename): "aixemu" or
 * AIXEMU_NODENAME -- never the Linux host's name, and consistent with
 * uname()'s nodename. */
static long k_gethostname(long buf, long n)
{
	const char *node = aixemu_nodename();
	size_t l = strlen(node);
	if ((size_t)n <= l) { set_errno(22); return -1; }
	memcpy((void *)buf, node, l + 1);
	return 0;
}

static long k_kgetpgidx(long pid) { return kret(lsys1(SYS_getpgid_, pid)); }
static long k_kgetsidx(long pid) { return kret(lsys1(SYS_getsid_, pid)); }

/* ---- *at calls: AIX AT_FDCWD is -2; AT_SYMLINK_NOFOLLOW 1, AT_REMOVEDIR 1
 * for unlinkat (measured). */
static long k_mkdirat(long d, long p, long m) { return kret(lsys3(SYS_mkdirat_, dirfd_to_linux(d), xpath(p), m)); }
static long k_unlinkat(long d, long p, long f) { return kret(lsys3(SYS_unlinkat_, dirfd_to_linux(d), xpath(p), f & 1 ? 0x200 : 0)); }
static long k_renameat(long d1, long a, long d2, long b)
{
	return kret(lsys4(SYS_renameat_, dirfd_to_linux(d1), a, dirfd_to_linux(d2), b));
}
static long k_linkat(long d1, long a, long d2, long b, long f)
{
	return kret(lsys(SYS_linkat_, dirfd_to_linux(d1), a, dirfd_to_linux(d2), b, f & 2 ? 0x400 : 0, 0));
}
static long k_symlinkat(long a, long d, long b) { return kret(lsys3(SYS_symlinkat_, a, dirfd_to_linux(d), b)); }
static long k_readlinkat(long d, long p, long b, long n) { return kret(lsys4(SYS_readlinkat_, dirfd_to_linux(d), xpath(p), b, n)); }
static long k_fchmodat(long d, long p, long m, long f) { return kret(lsys4(SYS_fchmodat_, dirfd_to_linux(d), xpath(p), m, 0)); }
static long k_fchownat(long d, long p, long u, long g, long f)
{
	return kret(lsys(SYS_fchownat_, dirfd_to_linux(d), xpath(p), u, g, f & 1 ? 0x100 : 0, 0));
}
/* utimensat(dirfd, path, struct timespec[2], flags): AIX timespec {i64 s;
 * long ns}; AIX UTIME_NOW -2, UTIME_OMIT -3 (Linux (1<<30)-1, (1<<30)-2). */
static long k_utimensat(long d, long p, long ts, long f)
{
	i64 t[4], *a = (i64 *)ts;
	if (a)
		for (int i = 0; i < 2; i++) {
			t[2 * i] = a[2 * i];
			t[2 * i + 1] = a[2 * i + 1] == -2 ? (1 << 30) - 1 : a[2 * i + 1] == -3 ? (1 << 30) - 2 : a[2 * i + 1];
		}
	return kret(lsys4(SYS_utimensat_, dirfd_to_linux(d), p ? xpath(p) : 0, a ? (long)t : 0, f & 1 ? 0x100 : 0));
}
static long k_setgroups(long n, long l) { return kret(lsys2(SYS_setgroups_, n, l)); }
static long k_sync(void) { lsys0(SYS_sync_); return 0; }

/* ---- signal state: sigsuspend/sigpending use the AIX sigset layout
 * (signal s is bit s-1 of word 0). sigaltstack's stack_t differs in field
 * order between AIX and Linux and needs a layout conversion (k_sigaltstack). */
void aixemu_set_a2l(const void *aset, void *lset);
void aixemu_set_l2a(const void *lset, void *aset);
static long k_sigsuspend(long set)
{
	u64 l = 0;	/* the kernel sigset: 8 bytes at both widths (see proc.c) */
	aixemu_set_a2l((const void *)set, &l);
	return kret(lsys2(SYS_rt_sigsuspend_, &l, 8));
}
static long k_sigpending(long set)
{
	u64 l = 0;
	long r = lsys2(SYS_rt_sigpending_, &l, 8);
	if (r >= 0)
		aixemu_set_l2a(&l, (void *)set);
	return kret(r);
}

/* AIX stack_t (sysroot structs/sigaltstack.h, 40 bytes) is
 * {void *ss_sp; unsigned long ss_size; int ss_flags} -- ss_size @+8,
 * ss_flags @+16. Linux ppc64 stack_t (qemu-ppc64 target_sigaltstack) is
 * {void *ss_sp; int ss_flags; size_t ss_size} -- ss_flags @+8, ss_size
 * @+16. The host sigaltstack (syscall 185, served inside qemu-ppc64's
 * target_restore_altstack) reads the Linux order, so the guest's AIX struct
 * must be reordered into it at this boundary, and the old state back. Passing
 * the AIX layout through made the host read ss_size from the guest's ss_flags
 * slot (0) and reject the install with ENOMEM -- and on big-endian ppc64 any
 * ss_size < 2^32 has its high word (read here as ss_flags) zero, so every
 * install failed, 64 KB and 1 MB alike. SS_ONSTACK/SS_DISABLE are 1/2 on both
 * sides, so only the field order differs. */
static long k_sigaltstack(long ss, long old)
{
	struct { void *sp; int flags; unsigned long size; } lss = {0}, lold = {0};
	if (ss) {
		lss.sp = *(void **)ss;
		lss.size = *(unsigned long *)(ss + 8);
		lss.flags = *(int *)(ss + 16);
	}
	long r = lsys2(SYS_sigaltstack_, ss ? (long)&lss : 0, old ? (long)&lold : 0);
	if (r >= 0 && old) {
		*(void **)old = lold.sp;
		*(unsigned long *)(old + 8) = lold.size;
		*(int *)(old + 16) = lold.flags;
	}
	return kret(r);
}

/* ---- kernel threads (verified on AIX 7.2, docs/abi/aixlibc.md):
 * thread_create(0, 0) reserves a thread and returns its id;
 * thread_setstate(id, struct tstate *new, old) starts it with the register
 * context at offset 0 (struct __context64: gpr 0, iar 264, lr 272, cr 288)
 * and the kernel stores the thread's errno at **errnop_addr (offset 576);
 * thread_terminate() ends the calling thread. Each is a Linux thread here. */
#define MAXT 1024
static struct kthread {
	i32 ltid;            /* Linux tid (written by clone) */
	i32 used;
	int **errnop;
	u64 ctx[904 / 8];
} kth[MAXT];
static i32 next_id = 1;

static struct kthread *by_id(long id)
{
	return id > 0 && id <= MAXT && kth[id - 1].used ? &kth[id - 1] : 0;
}

static struct kthread *current(void)
{
	i32 t = (i32)lsys0(SYS_gettid_);
	for (int i = 0; i < next_id - 1; i++)
		if (kth[i].used && kth[i].ltid == t)
			return &kth[i];
	return 0;
}

int **aixemu_thread_errnop(void)
{
	if (next_id == 1)
		return 0;    /* no threads yet: the main thread's errno */
	struct kthread *k = current();
	return k ? k->errnop : 0;
}

static long k_thread_create(long a, long b)
{
	i32 id = __atomic_fetch_add(&next_id, 1, __ATOMIC_SEQ_CST);
	if (id > MAXT) {
		set_errno(11); /* EAGAIN */
		return -1;
	}
	kth[id - 1].used = 1;
	return id;
}

long aixemu_clone(long flags, long stack, void *ctx, i32 *ptid);
static long k_thread_setstate(long id, long ts, long old)
{
	struct kthread *k = by_id(id);
	if (!k || !ts) {
		set_errno(22);
		return -1;
	}
	memcpy(k->ctx, (void *)ts, sizeof k->ctx);
	k->errnop = *(int ***)(ts + 576) ? (int **)*(int ***)(ts + 576) : 0;
	/* CLONE_VM|FS|FILES|SIGHAND|THREAD|SYSVSEM|PARENT_SETTID */
	long r = aixemu_clone(0x00150f00, k->ctx[1], k->ctx, &k->ltid);
	return r < 0 ? kret(r) : 0;
}

static long k_thread_terminate(void)
{
	struct kthread *k = current();
	if (k)
		k->used = 0;
	for (;;)
		lsys1(SYS_exit, 0);
}

static long k_thread_self(void)
{
	struct kthread *k = current();
	return k ? k - kth + 1 : lsys0(SYS_getpid);
}

u64 aixemu_sig_a2l(long sig);
static long k_thread_kill(long id, long sig)
{
	struct kthread *k = by_id(id);
	long lt = k ? k->ltid : id == lsys0(SYS_getpid) ? id : -1;
	if (lt < 0) {
		set_errno(3);
		return -1;
	}
	return kret(lsys3(250 /* tgkill */, lsys0(SYS_getpid), lt, aixemu_sig_a2l(sig)));
}

const struct kimpl aixemu_kimpls_ext[] = {
	{"thread_create", k_thread_create}, {"thread_setstate", k_thread_setstate},
	{"thread_terminate", k_thread_terminate}, {"thread_kill", k_thread_kill},
	{"mmap", k_mmap}, {"munmap", k_munmap}, {"mprotect", k_mprotect}, {"madvise", k_madvise},
	{"msync", k_msync}, {"_poll", k_poll}, {"_select", k_select}, {"_nsleep", k_nsleep},
	{"yield", k_yield}, {"times", k_times}, {"getrlimit64", k_getrlimit64},
	{"setrlimit64", k_setrlimit64}, {"gethostname", k_gethostname}, {"kgetpgidx", k_kgetpgidx},
	{"kgetsidx", k_kgetsidx}, {"_thread_self", k_thread_self}, {"thread_self", k_thread_self}, {"mkdirat", k_mkdirat},
	{"unlinkat", k_unlinkat}, {"renameat", k_renameat}, {"linkat", k_linkat},
	{"symlinkat", k_symlinkat}, {"readlinkat", k_readlinkat}, {"fchmodat", k_fchmodat},
	{"fchownat", k_fchownat}, {"utimensat", k_utimensat}, {"setgroups", k_setgroups},
	{"sync", k_sync}, {"_sigsuspend", k_sigsuspend}, {"_sigpending", k_sigpending},
	{"sigaltstack", k_sigaltstack},
	{0, 0},
};
