/* aixlibc: musl's syscall layer, routed to AIX kernel calls (aix/syscall.c).
 * Calls return -errno on failure, as musl expects. */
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
