/* aixlibc: AIX-specific libc interfaces built on the portable ones.
 *
 * Facts used here (sysroot/abi/*.facts, libc/abi/aixlibc.facts):
 * - off_t, time_t and ino_t are 64-bit in 64-bit AIX, so the large-file and
 *   time64 names are the plain functions; struct stat64 is struct stat.
 * - stat64x is 176 bytes with a 64-bit st_size at 40; the kernel's statx
 *   family fills it when asked with STX_64X (0x10); STX_LINK (1) is lstat.
 * - struct sigvec {handler; int sv_mask @8; int sv_flags @12}, 16 bytes.
 * - FP status flags are FPSCR exception bits (FP_INVALID 0x20000000 ...
 *   FP_INEXACT 0x02000000); trap enables are the FPSCR enable bits
 *   (TRP_INVALID 0x80 ... TRP_INEXACT 0x08); rounding FP_RND_RZ 0, RN 1,
 *   RP 2, RM 3. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <limits.h>
#include <pwd.h>
#include <grp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/sem.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>
#include "kernel.h"
#include "syscall.h"

/* ---- large-file and 64-bit-time names ---- */
int open64(const char *p, int f, ...)
{
	va_list ap;
	va_start(ap, f);
	int mode = va_arg(ap, int);
	va_end(ap);
	return open(p, f, mode);
}
int open64x(const char *p, int f, int mode, void *ext) { return open(p, f, mode); }
int creat64(const char *p, mode_t m) { return creat(p, m); }
off_t lseek64(int fd, off_t o, int w) { return lseek(fd, o, w); }
off_t llseek(int fd, off_t o, int w) { return lseek(fd, o, w); }
int ftruncate64(int fd, off_t n) { return ftruncate(fd, n); }
int truncate64(const char *p, off_t n) { return truncate(p, n); }
ssize_t pread64(int fd, void *b, size_t n, off_t o) { return pread(fd, b, n, o); }
ssize_t pwrite64(int fd, const void *b, size_t n, off_t o) { return pwrite(fd, b, n, o); }
void *mmap64(void *a, size_t n, int p, int f, int fd, off_t o) { return mmap(a, n, p, f, fd, o); }
int lockf64(int fd, int c, off_t n) { return lockf(fd, c, n); }
int posix_fadvise64(int fd, off_t o, off_t n, int a) { return posix_fadvise(fd, o, n, a); }
int posix_fallocate64(int fd, off_t o, off_t n) { return posix_fallocate(fd, o, n); }
int mkstemp64(char *t) { return mkstemp(t); }
int ftw64(const char *p, int (*fn)(const char *, const struct stat *, int), int n) { return ftw(p, fn, n); }
int nftw64(const char *p, int (*fn)(const char *, const struct stat *, int, struct FTW *), int n, int f)
{
	return nftw(p, fn, n, f);
}
int stat64(const char *p, struct stat *s) { return stat(p, s); }
int lstat64(const char *p, struct stat *s) { return lstat(p, s); }
int fstat64(int fd, struct stat *s) { return fstat(fd, s); }

#define STX_LINK 1
#define STX_64X 0x10
int stat64x(const char *p, void *s) { return __k_statx(p, s, 176, STX_64X); }
int lstat64x(const char *p, void *s) { return __k_statx(p, s, 176, STX_64X | STX_LINK); }
int fstat64x(int fd, void *s) { return __k_fstatx(fd, s, 176, STX_64X); }

DIR *opendir64(const char *p) { return opendir(p); }
DIR *fdopendir64(int fd) { return fdopendir(fd); }
struct dirent *readdir64(DIR *d) { return readdir(d); }
struct dirent *_readdir64(DIR *d) { return readdir(d); }
int readdir64_r(DIR *d, struct dirent *e, struct dirent **r) { return readdir_r(d, e, r); }
int closedir64(DIR *d) { return closedir(d); }
void rewinddir64(DIR *d) { rewinddir(d); }
void seekdir64(DIR *d, long o) { seekdir(d, o); }
long telldir64(DIR *d) { return telldir(d); }
int dirfd64(DIR *d) { return dirfd(d); }
int scandir64(const char *p, struct dirent ***l, int (*s)(const struct dirent *),
	      int (*c)(const struct dirent **, const struct dirent **))
{
	return scandir(p, l, s, c);
}
int alphasort64(const struct dirent **a, const struct dirent **b) { return alphasort(a, b); }

time_t time64(time_t *t) { return time(t); }
char *ctime64(const time_t *t) { return ctime(t); }
char *ctime64_r(const time_t *t, char *b) { return ctime_r(t, b); }
struct tm *localtime64(const time_t *t) { return localtime(t); }
struct tm *localtime64_r(const time_t *t, struct tm *r) { return localtime_r(t, r); }
struct tm *gmtime64(const time_t *t) { return gmtime(t); }
struct tm *gmtime64_r(const time_t *t, struct tm *r) { return gmtime_r(t, r); }
time_t mktime64(struct tm *t) { return mktime(t); }
double difftime64(time_t a, time_t b) { return difftime(a, b); }
char *asctime64(const struct tm *t) { return asctime(t); }
char *asctime64_r(const struct tm *t, char *b) { return asctime_r(t, b); }

/* ---- users and groups ---- */
struct passwd *_getpwuid_shadow(uid_t u, int shadow) { return getpwuid(u); }
struct passwd *_getpwnam_shadow(const char *n, int shadow) { return getpwnam(n); }
int _getpwuid_shadow_r(uid_t u, struct passwd *p, char *b, size_t n, struct passwd **r, int shadow)
{
	return getpwuid_r(u, p, b, n, r);
}
int _getpwnam_shadow_r(const char *nm, struct passwd *p, char *b, size_t n, struct passwd **r, int shadow)
{
	return getpwnam_r(nm, p, b, n, r);
}
int _posix_getpwnam_r(const char *nm, struct passwd *p, char *b, size_t n, struct passwd **r)
{
	return getpwnam_r(nm, p, b, n, r);
}
int _posix_getpwuid_r(uid_t u, struct passwd *p, char *b, size_t n, struct passwd **r)
{
	return getpwuid_r(u, p, b, n, r);
}
int _posix_getgrnam_r(const char *nm, struct group *g, char *b, size_t n, struct group **r)
{
	return getgrnam_r(nm, g, b, n, r);
}
int _posix_getgrgid_r(gid_t id, struct group *g, char *b, size_t n, struct group **r)
{
	return getgrgid_r(id, g, b, n, r);
}

/* AIX's configurable user-name limit (userpw.h caches it in __login_name_max). */
int __login_name_max;
int __get_login_name_max(void) { return 256; }

/* ---- AIX security and auditing: no privileges, nothing audited ---- */
int checkauths(const char *a, int m) { return -1; }
int privilege(int c) { return 0; }
int secure_system(void) { return 0; }
int auditwrite(char *e, int r, ...) { return 0; }

/* ---- widths ---- */
int mbswidth(const char *s, size_t n)
{
	int w = 0;
	mbstate_t st = {0};
	while (n && *s) {
		wchar_t c;
		size_t l = mbrtowc(&c, s, n, &st);
		if (l == (size_t)-1 || l == (size_t)-2)
			return -1;
		int cw = wcwidth(c);
		if (cw < 0)
			return -1;
		w += cw;
		s += l;
		n -= l;
	}
	return w;
}

/* ---- assertions ---- */
_Noreturn void __assert(const char *e, const char *f, int l)
{
	fprintf(stderr, "Assertion failed: %s, file %s, line %d\n", e, f, l);
	fflush(0);
	abort();
}

_Noreturn void __assert_c99(const char *e, const char *f, int l, const char *fn)
{
	fprintf(stderr, "Assertion failed: %s, function %s, file %s, line %d.\n", e, fn, f, l);
	fflush(0);
	abort();
}

/* ---- data that programs or the system libraries refer to ---- */
unsigned long __ssp_canary_word = 0xff0a000000000000UL;
long _libc_data_funcs[32], _libc_lock_funcs[32];

int __libC_was_init;
const double _DBLINF = __builtin_inf();
int _isinf(double x) { return __builtin_isinf(x) != 0; }

/* ---- recursive mutexes for system libraries (single-threaded libc) ---- */
int _rec_mutex_init(void *m) { return 0; }
int _rec_mutex_lock(void *m) { return 0; }
int _rec_mutex_unlock(void *m) { return 0; }
int _rec_mutex_trylock(void *m) { return 0; }
int _libc_callback_register(void *a, void *b) { return 0; }
int _libc_callback_remove(void *a) { return 0; }
int unatexit(void (*f)(void)) { return -1; }

/* ---- BSD-style signals ---- */
struct aix_sigvec { void (*sv_handler)(int); int sv_mask; int sv_flags; };
#ifdef __64BIT__
_Static_assert(sizeof(struct aix_sigvec) == 16, "struct sigvec");
#else
/* 32-bit: measured 12 bytes, sv_mask@4 sv_flags@8 (M5 task 3: abicheck -m32
 * against the AIX 7.2 reference headers, sys/signal.h). */
_Static_assert(sizeof(struct aix_sigvec) == 12, "struct sigvec");
_Static_assert(__builtin_offsetof(struct aix_sigvec, sv_mask) == 4, "sv_mask");
_Static_assert(__builtin_offsetof(struct aix_sigvec, sv_flags) == 8, "sv_flags");
#endif

static void mask_to_set(int m, sigset_t *s)
{
	sigemptyset(s);
	for (int i = 1; i <= 31; i++)
		if (m & (1u << (i - 1)))
			sigaddset(s, i);
}

static int set_to_mask(const sigset_t *s)
{
	int m = 0;
	for (int i = 1; i <= 31; i++)
		if (sigismember(s, i) == 1)
			m |= 1u << (i - 1);
	return m;
}

int sigvec(int sig, struct aix_sigvec *v, struct aix_sigvec *o)
{
	struct sigaction a, oa;
	if (v) {
		memset(&a, 0, sizeof a);
		a.sa_handler = v->sv_handler;
		mask_to_set(v->sv_mask, &a.sa_mask);
		a.sa_flags = v->sv_flags;
	}
	if (sigaction(sig, v ? &a : 0, &oa))
		return -1;
	if (o) {
		o->sv_handler = oa.sa_handler;
		o->sv_mask = set_to_mask(&oa.sa_mask);
		o->sv_flags = oa.sa_flags;
	}
	return 0;
}

int sigblock(int m)
{
	sigset_t s, o;
	mask_to_set(m, &s);
	sigprocmask(SIG_BLOCK, &s, &o);
	return set_to_mask(&o);
}

int sigsetmask(int m)
{
	sigset_t s, o;
	mask_to_set(m, &s);
	sigprocmask(SIG_SETMASK, &s, &o);
	return set_to_mask(&o);
}

/* ---- AIX atomic operations (sys/atomic_op.h) ---- */
int fetch_and_add(int *p, int v) { return __atomic_fetch_add(p, v, __ATOMIC_SEQ_CST); }
long fetch_and_addlp(long *p, long v) { return __atomic_fetch_add(p, v, __ATOMIC_SEQ_CST); }
unsigned fetch_and_and(unsigned *p, unsigned v) { return __atomic_fetch_and(p, v, __ATOMIC_SEQ_CST); }
unsigned fetch_and_or(unsigned *p, unsigned v) { return __atomic_fetch_or(p, v, __ATOMIC_SEQ_CST); }
unsigned long fetch_and_andlp(unsigned long *p, unsigned long v) { return __atomic_fetch_and(p, v, __ATOMIC_SEQ_CST); }
unsigned long fetch_and_orlp(unsigned long *p, unsigned long v) { return __atomic_fetch_or(p, v, __ATOMIC_SEQ_CST); }
int compare_and_swap(int *p, int *old, int new)
{
	return __atomic_compare_exchange_n(p, old, new, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}
int compare_and_swaplp(long *p, long *old, long new)
{
	return __atomic_compare_exchange_n(p, old, new, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}
int _check_lock(int *p, int old, int new)
{
	return !__atomic_compare_exchange_n(p, &old, new, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}
void _clear_lock(int *p, int v) { __atomic_store_n(p, v, __ATOMIC_SEQ_CST); }
int _safe_fetch(int *p) { return __atomic_load_n(p, __ATOMIC_SEQ_CST); }

/* ---- floating-point status and control (fpxcp.h, float.h, fptrap.h) ---- */
static unsigned get_fpscr(void)
{
	double d;
	__asm__ volatile("mffs %0" : "=f"(d));
	union { double d; unsigned long u; } x = {d};
	return (unsigned)x.u;
}

static void set_fpscr(unsigned v)
{
	union { double d; unsigned long u; } x = {.u = v};
	__asm__ volatile("mtfsf 0xff,%0" : : "f"(x.d));
}

#define FP_EXC 0x3e000000u   /* VX OX UX ZX XX */
#define FP_VXALL 0x01f80700u /* the individual invalid-operation causes */
#define TRP_ALL 0xf8u

int fp_read_rnd(void)
{
	static const int to_aix[4] = {1, 0, 2, 3}; /* RN RZ RP RM */
	return to_aix[get_fpscr() & 3];
}

int fp_swap_rnd(int r)
{
	static const unsigned from_aix[4] = {1, 0, 2, 3};
	int old = fp_read_rnd();
	set_fpscr((get_fpscr() & ~3u) | from_aix[r & 3]);
	return old;
}

unsigned fp_read_flag(void) { return get_fpscr() & FP_EXC; }
void fp_clr_flag(unsigned m)
{
	unsigned f = get_fpscr() & ~(m & FP_EXC);
	if (m & 0x20000000u)
		f &= ~FP_VXALL;
	set_fpscr(f);
}
void fp_set_flag(unsigned m) { set_fpscr(get_fpscr() | (m & FP_EXC)); }
unsigned fp_swap_flag(unsigned m)
{
	unsigned old = fp_read_flag();
	fp_clr_flag(FP_EXC);
	fp_set_flag(m);
	return old;
}
int fp_any_xcp(void) { return (get_fpscr() & FP_EXC) != 0; }
int fp_raise_xcp(unsigned m)
{
	fp_set_flag(m);
	return 0;
}
void fp_enable(unsigned m) { set_fpscr(get_fpscr() | (m & TRP_ALL)); }
void fp_disable(unsigned m) { set_fpscr(get_fpscr() & ~(m & TRP_ALL)); }
void fp_enable_all(void) { set_fpscr(get_fpscr() | TRP_ALL); }
void fp_disable_all(void) { set_fpscr(get_fpscr() & ~TRP_ALL); }
int fp_is_enabled(unsigned m) { return (get_fpscr() & m & TRP_ALL) != 0; }
int fp_trapstate(int s) { return 0; }   /* FP_TRAP_OFF: traps are not precise-enabled */
int fp_trap(int s) { return 0; }

/* ---- miscellaneous ---- */
pid_t wait4(pid_t pid, int *st, int opt, struct rusage *ru)
{
	return syscall_cp(SYS_wait4, pid, st, opt, ru);
}
pid_t wait3(int *st, int opt, struct rusage *ru) { return wait4(-1, st, opt, ru); }
ssize_t readx(int fd, void *b, size_t n, long ext) { return read(fd, b, n); }
ssize_t writex(int fd, const void *b, size_t n, long ext) { return write(fd, b, n); }
ssize_t read64x(int fd, void *b, size_t n, long ext) { return read(fd, b, n); }
ssize_t write64x(int fd, const void *b, size_t n, long ext) { return write(fd, b, n); }
int nsleep(struct timespec *r, struct timespec *m) { return nanosleep(r, m); }
pid_t kgetpgrp(void) { return getpgrp(); }
char *getwd(char *b)
{
	if (!getcwd(b, PATH_MAX)) {
		strcpy(b, strerror(errno));
		return 0;
	}
	return b;
}

int semop(int id, struct sembuf *ops, size_t n) { return __k___semop(id, ops, n); }
long thread_self(void) { return __k__thread_self(); }

/* ---- run-time loading: not yet connected to the system loader ---- */
static const char *dl_err;
void *dlopen(const char *path, int mode)
{
	dl_err = "dlopen: run-time loading is not supported by aixlibc yet";
	return 0;
}
void *dlsym(void *h, const char *name)
{
	dl_err = "dlsym: run-time loading is not supported by aixlibc yet";
	return 0;
}
int dlclose(void *h) { return 0; }
char *dlerror(void)
{
	const char *e = dl_err;
	dl_err = 0;
	return (char *)e;
}

int mount(const char *dev, const char *dir, int flags)
{
	errno = ENOSYS;
	return -1;
}

/* ---- AIX user database (usersec.h): no extended attributes available ---- */
int setuserdb(int mode) { return 0; }
int enduserdb(void) { return 0; }
int getuserattr(char *user, char *attr, void *val, int type)
{
	errno = ENOENT;
	return -1;
}
int putuserattr(char *user, char *attr, void *val, int type)
{
	errno = EPERM;
	return -1;
}
void *getuserattrs(char *user, void *attrs, int n)
{
	errno = ENOENT;
	return 0;
}
int getpcred(int *which) { errno = ENOSYS; return 0; }
int setpcred(char *user, char **cred) { return 0; }
char **getpenv(int which) { return 0; }
int setpenv(char *user, int flags, char **env, char *cmd) { errno = ENOSYS; return -1; }
int ruserok(const char *h, int su, const char *ru, const char *lu) { return -1; }
int priv_raise(void *p) { return 0; }
int priv_lower(void *p) { return 0; }
long wpar_getcid(void) { return 0; }      /* the global environment */
int rascntl(int a, void *b, int c) { return 0; }
