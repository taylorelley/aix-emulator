/* aixlibc 32-bit: musl's syscall layer, routed to AIX kernel calls
 * (aix/syscall.c) exactly as the 64-bit layer does -- the project never
 * uses musl's sc layer. The /unix k* import mechanism is measured
 * width-invariant: SV3264 count 558=558, and a 32-bit process round-trips
 * data through kwrite/kread/kwritev/kreadv/kopen imported with the same
 * syscall3264 keyword (M5 survey area 2; sysroot/abi/abi32.md "SV3264
 * kernel-call runtime gate"; tests/aixemu/progs/k32kcall).
 *
 * Arg passing: __aix_syscall takes `long` args, and the AIX 32-bit kernel
 * interface passes 32-bit args (off_t/time_t/ino_t are 4 bytes --
 * sysroot/abi/abi32/core.facts + alltypes.facts), so no register splitting
 * is needed and __SYSCALL_LL_E passes the value through as the 64-bit
 * layer does. (A value that does not fit 32 bits cannot be expressed in
 * the 32-bit interface anyway; musl's arch/powerpc two-halves split is a
 * Linux-register convention we do not use.) */
#define __SYSCALL_LL_E(x) (x)
#define __SYSCALL_LL_O(x) (x)

long __aix_syscall(long, long, long, long, long, long, long);
static inline long __syscall0(long n) { return __aix_syscall(n, 0, 0, 0, 0, 0, 0); }
static inline long __syscall1(long n, long a) { return __aix_syscall(n, a, 0, 0, 0, 0, 0); }
static inline long __syscall2(long n, long a, long b) { return __aix_syscall(n, a, b, 0, 0, 0, 0); }
static inline long __syscall3(long n, long a, long b, long c) { return __aix_syscall(n, a, b, c, 0, 0, 0); }
static inline long __syscall4(long n, long a, long b, long c, long d) { return __aix_syscall(n, a, b, c, d, 0, 0); }
static inline long __syscall5(long n, long a, long b, long c, long d, long e) { return __aix_syscall(n, a, b, c, d, e, 0); }
static inline long __syscall6(long n, long a, long b, long c, long d, long e, long f) { return __aix_syscall(n, a, b, c, d, e, f); }
#define SYSCALL_NO_TLS 1
#define IPC_64 0