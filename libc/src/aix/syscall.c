/* aixlibc: musl's system-call requests, served by AIX kernel calls.
 *
 * musl sources ask for Linux-named system calls (SYS_* in
 * arch/aix/bits/syscall.h); this table maps each to the AIX kernel call that
 * does the same job. Arguments already carry AIX values (musl is compiled
 * against the AIX headers: O_*, AT_FDCWD, signal numbers, errno values, struct
 * layouts). Requests whose Linux argument structures differ from AIX's are
 * handled by AIX-specific source files instead (stat, readdir, sigaction,
 * termios ...). Unknown requests fail with ENOSYS.
 *
 * Return convention (musl): result, or -errno. */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <time.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include "kernel.h"
#include "aix_td.h"

#define R(x) ret((long)(x))
/* The failing call's errno: the kernel stores it in the calling thread's
 * cell (tstate errnop_addr; the main thread's is the /unix errno), so a
 * worker's error is not in __k_errno. Before start() sets the main
 * descriptor up, errno_loc is still 0: fall back to the /unix errno. */
static int kerr(void)
{
	int *ep = __aix_current_td()->errno_loc;
	return ep ? *ep : __k_errno;
}

static long ret(long r)
{
	return r == -1 ? -kerr() : r;
}

/* AIX ID selectors for getuidx/setuidx (aixemu.md) */
#define ID_EFFECTIVE 1
#define ID_REAL 2
#define ID_SAVED 4

/* timestruc_t: {time_t tv_sec; int tv_nsec}; 16 bytes at 64-bit
 * (aixemu.md: incinterval), 8 at 32-bit (abi32.md), so no explicit pad. */
struct tstruc { long s; int ns; };
_Static_assert(sizeof(struct tstruc) == (sizeof(long) == 8 ? 16 : 8), "timestruc_t");

/* musl's rt_sigaction request/response buffer: musl's struct k_sigaction
 * (src/internal/ksigaction.h) with SA_RESTORER defined on this target:
 * handler @0, flags @8, restorer @16, unsigned mask[2] @24 -- two 4-byte
 * words, 8 bytes total, so the struct is exactly 32 bytes. musl copies
 * only those 8 mask bytes in and out (src/signal/sigaction.c:
 * memcpy(..., _NSIG/8), _NSIG 65). Offsets confirmed in the compiled musl
 * (build/libc/obj/signal_sigaction.c.o). */
struct musl_ksa { unsigned long handler, flags, restorer; unsigned mask[2]; };

/* AIX struct sigaction for the _sigaction kernel call (aixemu/proc.c
 * k_sigaction): handler @0, sa_mask @8 (4 words, signal s = bit s-1 of
 * word 0), int sa_flags @40; 48 bytes. */
struct aix_sigaction { unsigned long handler, mask[4]; int flags, pad; };

static long brk_cur;

long __aix_syscall(long n, long a, long b, long c, long d, long e, long f)
{
	long r;
	switch (n) {
	case SYS_read: return R(__k_kread(a, (void *)b, c));
	case SYS_write: return R(__k_kwrite(a, (void *)b, c));
	case SYS_readv: return R(__k_kreadv(a, (void *)b, c));
	case SYS_writev: return R(__k_kwritev(a, (void *)b, c));
	case SYS_pread64: return R(__k_kpread(a, (void *)b, c, d));
	case SYS_pwrite64: return R(__k_kpwrite(a, (void *)b, c, d));
	case SYS_open: return R(__k_kopen((void *)a, b, c));
	case SYS_openat: return R(__k_kopenxat(a, (void *)b, c, d, 0));
	case SYS_close: return R(__k_close(a));
	case SYS_lseek: {
		long res;
		r = __k_klseek(a, b, c, &res);
		return r == -1 ? -kerr() : res;
	}
	case SYS_fcntl: return R(__k_kfcntl(a, b, c));
	case SYS_ioctl: return R(__k_kioctl(a, b, (void *)c, 0));
	case SYS_dup: return R(__k_kfcntl(a, F_DUPFD, 0));
	case SYS_dup2:
	case SYS_dup3:
		if (a == b)
			return R(__k_kfcntl(a, F_GETFD, 0)) < 0 ? -EBADF : b;
		__k_close(b);
		r = __k_kfcntl(a, F_DUPFD, b);
		if (r != -1 && r != b) {
			__k_close(r);
			return -EBUSY;
		}
		if (r != -1 && n == SYS_dup3 && (c & O_CLOEXEC))
			__k_kfcntl(r, F_SETFD, FD_CLOEXEC);
		return R(r);
	case SYS_pipe: return R(__k_pipe((int *)a));
	case SYS_pipe2: {
		int *fd = (int *)a;
		if (__k_pipe(fd))
			return -kerr();
		for (int i = 0; i < 2; i++) {
			if (b & O_CLOEXEC)
				__k_kfcntl(fd[i], F_SETFD, FD_CLOEXEC);
			if (b & O_NONBLOCK)
				__k_kfcntl(fd[i], F_SETFL, __k_kfcntl(fd[i], F_GETFL, 0) | O_NONBLOCK);
		}
		return 0;
	}
	case SYS_access: return R(__k_access((void *)a, b));
	case SYS_faccessat: return R(__k_faccessat(a, (void *)b, c, d));
	case SYS_chdir: return R(__k_chdir((void *)a));
	case SYS_fchdir: return R(__k_fchdir(a));
	case SYS_umask: return __k_umask(a);
	case SYS_unlink: return R(__k_unlink((void *)a));
	case SYS_unlinkat: return R(__k_unlinkat(a, (void *)b, c));
	case SYS_rmdir: return R(__k_rmdir((void *)a));
	case SYS_mkdir: return R(__k_mkdir((void *)a, b));
	case SYS_mkdirat: return R(__k_mkdirat(a, (void *)b, c));
	case SYS_rename: return R(__k_rename((void *)a, (void *)b));
	case SYS_renameat: return R(__k_renameat(a, (void *)b, c, (void *)d));
	case SYS_link: return R(__k_link((void *)a, (void *)b));
	case SYS_linkat: return R(__k_linkat(a, (void *)b, c, (void *)d, e));
	case SYS_symlink: return R(__k_symlink((void *)a, (void *)b));
	case SYS_symlinkat: return R(__k_symlinkat((void *)a, b, (void *)c));
	case SYS_readlink: return R(__k_readlink((void *)a, (void *)b, c));
	case SYS_readlinkat: return R(__k_readlinkat(a, (void *)b, (void *)c, d));
	case SYS_chmod: return R(__k_chmod((void *)a, b));
	case SYS_fchmod: return R(__k_fchmod(a, b));
	case SYS_fchmodat: return R(__k_fchmodat(a, (void *)b, c, d));
	case SYS_chown: return R(__k_chown((void *)a, b, c));
	case SYS_lchown: return R(__k_lchown((void *)a, b, c));
	case SYS_fchown: return R(__k_fchown(a, b, c));
	case SYS_fchownat: return R(__k_fchownat(a, (void *)b, c, d, e));
	case SYS_truncate: return R(__k_truncate((void *)a, b));
	case SYS_ftruncate: return R(__k_ftruncate(a, b));
	case SYS_fsync:
	case SYS_fdatasync: return R(__k_fsync(a));
	case SYS_sync: __k_sync(); return 0;
	case SYS_uname: return R(__k_uname((void *)a));
	case SYS_utimensat: return R(__k_utimensat(a, (void *)b, (void *)c, d));

	case SYS_getpid: return __k__getpid();
	case SYS_getppid: return __k__getppid();
	case SYS_gettid: return __k__getpid();
	case SYS_getuid: return __k_getuidx(ID_REAL);
	case SYS_geteuid: return __k_getuidx(ID_EFFECTIVE);
	case SYS_getgid: return __k_getgidx(ID_REAL);
	case SYS_getegid: return __k_getgidx(ID_EFFECTIVE);
	case SYS_setuid: return R(__k_setuidx(ID_EFFECTIVE | ID_REAL | ID_SAVED, a));
	case SYS_setgid: return R(__k_setgidx(ID_EFFECTIVE | ID_REAL | ID_SAVED, a));
	case SYS_setreuid:
		if (a != -1 && __k_setuidx(ID_REAL, a)) return -kerr();
		return b == -1 ? 0 : R(__k_setuidx(ID_EFFECTIVE, b));
	case SYS_setregid:
		if (a != -1 && __k_setgidx(ID_REAL, a)) return -kerr();
		return b == -1 ? 0 : R(__k_setgidx(ID_EFFECTIVE, b));
	case SYS_setresuid:
		if (a != -1 && __k_setuidx(ID_REAL, a)) return -kerr();
		if (b != -1 && __k_setuidx(ID_EFFECTIVE, b)) return -kerr();
		return c == -1 ? 0 : R(__k_setuidx(ID_SAVED, c));
	case SYS_setresgid:
		if (a != -1 && __k_setgidx(ID_REAL, a)) return -kerr();
		if (b != -1 && __k_setgidx(ID_EFFECTIVE, b)) return -kerr();
		return c == -1 ? 0 : R(__k_setgidx(ID_SAVED, c));
	case SYS_getgroups: return R(__k_getgroups(a, (void *)b));
	case SYS_setgroups: return R(__k_setgroups(a, (void *)b));
	case SYS_setpgid: return R(__k__setpgid(a, b));
	case SYS_getpgid: return a ? R(__k_kgetpgidx(a)) : __k__getpgrp();
	case SYS_setsid: return R(__k__setsid());
	case SYS_getsid: return R(__k_kgetsidx(a));
	case SYS_kill: return R(__k_kill(a, b));
	case SYS_tkill:
	case SYS_tgkill: return R(__k_kill(__k__getpid(), n == SYS_tkill ? b : c));
	case SYS_exit:
	case SYS_exit_group: for (;;) __k__exit(a);
	case SYS_fork: return R(__k_kfork());
	case SYS_execve: return R(__k_execve((void *)a, (void *)b, (void *)c));
	case SYS_wait4: return R(__k_kwaitpid((int *)b, a, c, (void *)d, 0));

	case SYS_brk:
		/* Linux brk(addr) returns the new break; on AIX sbrk moves it. */
		if (!brk_cur)
			brk_cur = (long)__k_sbrk(0);
		if (a > brk_cur && __k_sbrk(a - brk_cur) != (void *)-1)
			brk_cur = a;
		return brk_cur;
	case SYS_mmap: {
		void *p = __k_mmap((void *)a, b, c, d, e, f);
		return p == (void *)-1 ? -kerr() : (long)p;
	}
	case SYS_munmap: return R(__k_munmap((void *)a, b));
	case SYS_mprotect: return R(__k_mprotect((void *)a, b, c));
	case SYS_madvise: return R(__k_madvise((void *)a, b, c));
	case SYS_msync: return R(__k_msync((void *)a, b, c));
	case SYS_mremap: return -ENOSYS;
	case SYS_sched_yield: __k_yield(); return 0;
	case SYS_futex: {
		/* musl passes the op in the 2nd arg with the private/flags bits
		 * set; mask them (FUTEX_WAIT 0, FUTEX_WAKE 1). a=addr, b=op,
		 * c=val/cnt, d=timespec (wait only). */
		unsigned op = b & 0x7f;
		if (op == 0) return __aix_futex_wait((int *)a, c, (const struct timespec *)d);
		if (op == 1) return __aix_futex_wake((int *)a, c);
		return -ENOSYS;
	}
	case SYS_times: return R(__k_times((void *)a));
	case SYS_prlimit64:
		if (a) return -ENOSYS;
		if (c && __k_setrlimit64(b, (void *)c)) return -kerr();
		return d ? R(__k_getrlimit64(b, (void *)d)) : 0;
	case SYS_getrlimit: return R(__k_getrlimit64(a, (void *)b));
	case SYS_setrlimit: return R(__k_setrlimit64(a, (void *)b));

	case SYS_nanosleep:
	case SYS_clock_nanosleep: {
		const struct timespec *ts = (void *)(n == SYS_nanosleep ? a : c);
		struct timespec *rem = (void *)(n == SYS_nanosleep ? b : d);
		struct tstruc t = {ts->tv_sec, (int)ts->tv_nsec}, left = {0};
		r = __k__nsleep(&t, &left);
		if (r && rem) {
			rem->tv_sec = left.s;
			rem->tv_nsec = left.ns;
		}
		return R(r);
	}
	case SYS_setitimer:
	case SYS_getitimer: {
		/* ITIMER_REAL only: AIX itimerstruc_t {interval, value}, each a timestruc */
		struct tstruc nv[2], ov[2];
		const long *v = (void *)(n == SYS_setitimer ? b : 0);
		long *o = (void *)(n == SYS_setitimer ? c : b);
		if (a != 0) return -EINVAL;
		if (v) {
			nv[0] = (struct tstruc){v[0], (int)v[1] * 1000};
			nv[1] = (struct tstruc){v[2], (int)v[3] * 1000};
		}
		if (__k_incinterval(0, v ? nv : 0, ov)) return -kerr();
		if (o) {
			o[0] = ov[0].s, o[1] = ov[0].ns / 1000;
			o[2] = ov[1].s, o[3] = ov[1].ns / 1000;
		}
		return 0;
	}
	case SYS_poll: return R(__k__poll((void *)a, b, c));

	case SYS_rt_sigaction: {
		/* musl's __libc_sigaction request -> the AIX _sigaction kernel
		 * call (which aixemu implements, including readback). Signal
		 * numbers and sa_flags are already AIX values (the staged
		 * headers carry them); musl's sa_handler/sa_sigaction union
		 * needs no split -- the kernel's delivery trampoline calls
		 * every handler with (sig, siginfo *, ucontext *), and
		 * SIG_DFL/SIG_IGN (handler 0/1) pass through as-is. Only
		 * SA_RESTORER (0x04000000) is a Linux-ism musl ORs into the
		 * flags: drop it, so the kernel stores and reads back exactly
		 * the AIX flags the guest set. The mask crosses as 8 raw bytes
		 * (memcpy both ways): musl's mask is unsigned[2] and AIX's
		 * word 0 is unsigned long -- the same 8 bytes verbatim -- so
		 * no field of musl_ksa can address past musl's 32-byte
		 * struct, and musl reads back exactly 8 bytes (no pad word
		 * to clear). */
		struct musl_ksa *ksa = (struct musl_ksa *)b, *ko = (struct musl_ksa *)c;
		struct aix_sigaction act, oact;
		if (ksa) {
			act.handler = ksa->handler;
			memcpy(&act.mask[0], ksa->mask, sizeof ksa->mask);
			act.mask[1] = act.mask[2] = act.mask[3] = 0;
			act.flags = (int)(ksa->flags & ~0x04000000UL);
			act.pad = 0;
		}
		memset(&oact, 0, sizeof oact);
		r = __k__sigaction(a, ksa ? &act : 0, ko ? &oact : 0);
		if (!r && ko) {
			ko->handler = oact.handler;
			ko->flags = (unsigned long)oact.flags;
			memcpy(ko->mask, &oact.mask[0], sizeof ko->mask);
		}
		return R(r);
	}
	case SYS_rt_sigprocmask: return R(__k_sigprocmask(a, (void *)b, (void *)c));
	case SYS_rt_sigsuspend: return R(__k__sigsuspend((void *)a));
	case SYS_rt_sigpending: return R(__k__sigpending((void *)a));
	case SYS_sigaltstack: return R(__k_sigaltstack((void *)a, (void *)b));

	case SYS_socket: return R(__k_socket(a, b, c));
	case SYS_socketpair: return R(__k_socketpair(a, b, c, (int *)d));
	case SYS_bind: return R(__k_bind(a, (void *)b, c));
	case SYS_listen: return R(__k_listen(a, b));
	case SYS_shutdown: return R(__k_shutdown(a, b));
	case SYS_connect: return R(__k_connext(a, (void *)b, c));
	case SYS_accept: return R(__k_accept1(a, (void *)b, (void *)c));
	case SYS_accept4:
		r = __k_accept1(a, (void *)b, (void *)c);
		if (r >= 0 && (d & SOCK_CLOEXEC)) __k_kfcntl(r, F_SETFD, FD_CLOEXEC);
		return R(r);
	case SYS_getsockname: return R(__k_ngetsockname(a, (void *)b, (void *)c));
	case SYS_getpeername: return R(__k_ngetpeername(a, (void *)b, (void *)c));
	case SYS_setsockopt: return R(__k_setsockopt(a, b, c, (void *)d, e));
	case SYS_getsockopt: return R(__k_getsockopt(a, b, c, (void *)d, (void *)e));
	case SYS_sendto: return R(__k__esendto(a, (void *)b, c, d, (void *)e, f));
	case SYS_recvfrom: return R(__k__enrecvfrom(a, (void *)b, c, d, (void *)e, (void *)f));
	case SYS_sendmsg: return R(__k__esendmsg(a, (void *)b, c));
	case SYS_recvmsg: return R(__k__enrecvmsg(a, (void *)b, c));
	}
	return -ENOSYS;
}
