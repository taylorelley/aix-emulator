/* aixemu: freestanding runtime for the loader (Linux ppc64 big-endian, ELFv1). */
#ifndef AIXEMU_SYS_H
#define AIXEMU_SYS_H

/* u64/i64 are 64-bit quantities (guest addresses, XCOFF64 fields, file offsets)
 * regardless of the host word size, so they must not ride on `long` (which is
 * 32-bit in a 32-bit build). On a 64-bit host `long` is already 64-bit and is
 * kept verbatim, so the ppc64 build is unchanged; a 32-bit build falls back to
 * `long long`. This keeps the loader source width-neutral (it compiles at both
 * widths -- the 32-bit emulator binary itself is a later task). */
#if __SIZEOF_LONG__ == 8
typedef unsigned long u64;
typedef long i64;
#else
typedef unsigned long long u64;
typedef long long i64;
#endif
typedef unsigned int u32;
typedef int i32;
typedef unsigned short u16;
typedef short i16;
typedef unsigned char u8;
typedef unsigned long size_t;
#define NULL ((void *)0)

/* Linux powerpc syscall numbers (linux-user/ppc/syscall.tbl). */
enum {
	SYS_exit = 1, SYS_read = 3, SYS_write = 4, SYS_close = 6, SYS_execve = 11, SYS_chdir = 12,
	SYS_lseek = 19, SYS_getpid = 20, SYS_getuid = 24, SYS_kill = 37, SYS_dup = 41, SYS_brk = 45,
	SYS_getgid = 47, SYS_geteuid = 49, SYS_getegid = 50, SYS_ioctl = 54, SYS_fcntl = 55,
	SYS_umask = 60, SYS_getppid = 64, SYS_gettimeofday = 78, SYS_mmap = 90, SYS_munmap = 91,
	SYS_fstat = 108, SYS_fstat64 = 197, SYS_wait4 = 114, SYS_uname = 122, SYS_mprotect = 125, SYS_readv = 145,
	SYS_writev = 146, SYS_sched_yield = 158, SYS_nanosleep = 162, SYS_poll = 167,
	SYS_rt_sigaction = 173, SYS_rt_sigprocmask = 174, SYS_pread64 = 179, SYS_pwrite64 = 180,
	SYS_getcwd = 182, SYS_getdents64 = 202, SYS_gettid = 207, SYS_exit_group = 234,
	SYS_clock_gettime = 246, SYS_openat = 286, SYS_mkdirat = 287, SYS_newfstatat = 291,
	SYS_unlinkat = 292, SYS_renameat = 293, SYS_readlinkat = 296, SYS_faccessat = 298,
	SYS_dup3 = 316, SYS_pipe2 = 317,
};

/* Returns the result, or -errno on failure (Linux convention). */
static inline long lsys(long n, long a, long b, long c, long d, long e, long f)
{
	register long r0 __asm__("r0") = n;
	register long r3 __asm__("r3") = a;
	register long r4 __asm__("r4") = b;
	register long r5 __asm__("r5") = c;
	register long r6 __asm__("r6") = d;
	register long r7 __asm__("r7") = e;
	register long r8 __asm__("r8") = f;
	__asm__ volatile("sc\n\tbns+ 1f\n\tneg %1,%1\n1:"
			 : "+r"(r0), "+r"(r3), "+r"(r4), "+r"(r5), "+r"(r6), "+r"(r7), "+r"(r8)
			 :
			 : "memory", "cr0", "r9", "r10", "r11", "r12", "ctr", "xer");
	return r3;
}
#define lsys0(n) lsys(n, 0, 0, 0, 0, 0, 0)
#define lsys1(n, a) lsys(n, (long)(a), 0, 0, 0, 0, 0)
#define lsys2(n, a, b) lsys(n, (long)(a), (long)(b), 0, 0, 0, 0)
#define lsys3(n, a, b, c) lsys(n, (long)(a), (long)(b), (long)(c), 0, 0, 0)
#define lsys4(n, a, b, c, d) lsys(n, (long)(a), (long)(b), (long)(c), (long)(d), 0, 0)
#define lsys5(n, a, b, c, d, e) lsys(n, (long)(a), (long)(b), (long)(c), (long)(d), (long)(e), 0)
#define lsys6(n, a, b, c, d, e, f) lsys(n, (long)(a), (long)(b), (long)(c), (long)(d), (long)(e), (long)(f))

#define AT_FDCWD (-100)
#define PROT_READ 1
#define PROT_WRITE 2
#define PROT_EXEC 4
#define MAP_PRIVATE 0x02
#define MAP_FIXED 0x10
#define MAP_ANONYMOUS 0x20

/* rt.c */
void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
void *memset(void *, int, size_t);
int memcmp(const void *, const void *, size_t);
size_t strlen(const char *);
int strcmp(const char *, const char *);
int strncmp(const char *, const char *, size_t);
char *strchr(const char *, int);
char *strrchr(const char *, int);
char *getenv_host(const char *);
void eprintf(const char *, ...);
int snprintf_s(char *, size_t, const char *, ...);
_Noreturn void die(const char *, ...);
void *xalloc(size_t);
void *map_anon(u64 addr, u64 size, int prot);
u8 *read_file(const char *path, u64 *size);
extern char **host_environ;

/* kernel.c */
u64 kernel_resolve(const char *name, int cls, u64 value);
void kernel_setup(void);
u64 kernel_init_routine(void);
extern int trace;

/* start.S */
void aixemu_call_desc(u64 desc);

/* xcoff.c */
struct module;
struct module *load_module(const char *spec, int is_exe);
u64 module_entry(struct module *);
u64 module_data_base(struct module *);
struct module *module_exe(void);
u64 module_symbol_addr(struct module *, const char *);
void module_where(u64 addr, char *buf, size_t n);
extern const char *const *lib_search;
/* AIX timestruc_t {time_t tv_sec; i32 tv_nsec}: 16 bytes at 64-bit
 * (docs/abi/aixemu.md incinterval), 8 at 32-bit (docs/abi/abi32.md). Each
 * loader runs guests of its own width, so `long` is the guest's time_t. */
#define TS_SIZE (sizeof(long) == 8 ? 16 : 8)
static inline i64 ts_sec(const unsigned char *p) { return *(const long *)p; }
static inline i32 ts_nsec(const unsigned char *p) { return *(const i32 *)(p + sizeof(long)); }
static inline void ts_put(unsigned char *p, i64 s, i32 ns)
{
	*(long *)p = (long)s;
	*(i32 *)(p + sizeof(long)) = ns;
}

#endif
