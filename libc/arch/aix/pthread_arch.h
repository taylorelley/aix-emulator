/* aixlibc: the thread pointer. Single-threaded for now: every thread
 * descriptor lookup returns the main thread's (aix/thread.c). */
extern char __aix_thread0[];
static inline uintptr_t __get_tp()
{
	return (uintptr_t)__aix_thread0;
}

#define TP_OFFSET 0
#define DTP_OFFSET 0
#define MC_PC jmp_context.iar
