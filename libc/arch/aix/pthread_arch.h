/* aixlibc: the thread pointer. On AIX 64-bit, r13 is reserved and holds the
 * current thread pointer (AIX 7.2 "Register usage and conventions": GPR13
 * reserved; "the current thread pointer is always contained in gpr13").
 * The kernel sets gpr13 from the tstate at thread start (docs/abi/aixlibc.md
 * § Kernel threads); start.c sets it for the main thread.
 * Shared with the 32-bit layer (libc/arch/aix32): r13-as-thread-pointer is
 * *(assumed)* at 32-bit -- measured only at 64-bit so far; the M5 task-3
 * 32-bit hello gate exercises it at process start (start.c runs via
 * __mod_init and dereferences the td behind r13). */
static inline uintptr_t __get_tp()
{
	register uintptr_t tp __asm__("r13");
	__asm__ ("" : "=r" (tp) );
	return tp;
}

#define TP_OFFSET 0
#define DTP_OFFSET 0
#define MC_PC jmp_context.iar
