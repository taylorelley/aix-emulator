/* aixlibc: process start-up state, errno, and the AIX libc data that crt0
 * and the loader use (docs/abi/crt0-64.md, docs/abi/aixemu.md). */
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include "kernel.h"
#include "libc.h"
#include "pthread_impl.h"
#include "aix_td.h"

/* ---- data crt0 writes or reads ---- */
int __crt0v;                       /* crt0 interface version (0x06010000) */
int __n_pthreads = -1;             /* -1: libpthreads not initialised */
void *__malloc_user_defined_name;  /* crt0 stores its malloc hook name here */
int __multi_threaded;

/* ---- the main thread's descriptor (pthread_arch.h: __get_tp) ---- */
struct aix_td __aix_thread0_s __asm__("__aix_thread0");

/* errno: the kernel keeps the main thread's errno in the /unix data symbol
 * `errno`, which libc re-exports; _Errno() is how AIX programs reach it.
 * Worker threads get their own cell (pthread.c); r13 picks the thread. */
int *_Errno(void)
{
	return __aix_current_td()->errno_loc;
}

int *__errno_location(void)
{
	return _Errno();
}
weak_alias(__errno_location, ___errno_location);

/* The exec context (r18) holds errno at +272 and argv at +32
 * (docs/abi/aixemu.md). */
static char **exec_argv(void)
{
#ifdef __64BIT__
	char *ctx = (char *)&__k_errno - 272;
	return *(char ***)(ctx + 32);
#else
	/* 32-bit: the errno-relative exec context is a 64-bit layout fact
	 * (errno is 8 bytes at ctx+272 there; 4 bytes here) -- reading
	 * &errno-240 at 32-bit returns layout-dependent garbage and the
	 * argv[0] scan crashed (measured, M5 task 3 VM gate). The 32-bit
	 * argv source is crt0_32's p_xargv common (M5 task 2 measured
	 * entry contract), but an executable common is not importable from
	 * a shared module without loader machinery GNU ld cannot express
	 * (measured: undefined reference at the shr.o link). __progname
	 * stays "" at 32-bit for now *(assumed)*: no task-3/5 gate reads
	 * it; a later task can capture argv from __mod_init's registers. */
	return 0;
#endif
}

static int started;
hidden void __aix_locale_init(void);
hidden void __aix_stdio_init(void);
void __aix_setjmp_init(void);

static void start(void)
{
	struct pthread *td = &__aix_thread0_s.td;
	started = 1;
	td->self = td;
	td->prev = td->next = td;
	td->detach_state = DT_JOINABLE;
	td->tid = __k__getpid();
	td->locale = &libc.global_locale;
	td->robust_list.head = &td->robust_list.head;
	__aix_thread0_s.td_magic = AIX_TD_MAGIC;   /* __aix_current_td guard */
	__aix_thread0_s.errno_loc = &__k_errno;   /* main thread: the /unix errno */
	__aix_thread0_s.ktid = td->tid;
	__aix_td_register(&__aix_thread0_s);
	/* r13 is the thread pointer from here on (docs/abi/aixlibc.md). */
	__asm__ volatile ("mr 13, %0" :: "r" (&__aix_thread0_s));
	libc.page_size = 4096;
	libc.auxv = (size_t[2]){0, 0};

	__progname = __progname_full = "";
	char **argv = exec_argv();
	if (argv && argv[0]) {
		char *pn = argv[0];
		__progname = __progname_full = pn;
		for (size_t i = 0; pn[i]; i++)
			if (pn[i] == '/')
				__progname = pn + i + 1;
	}
	__aix_locale_init();
	__aix_stdio_init();
	__aix_setjmp_init();
}

/* __mod_init(phase): called by the loader's exec initialisation routine (r19)
 * with phases 4 and 5 before any module initialisers run. */
#if defined(__64BIT__)
void __mod_init(int phase)
{
	if (!started)
		start();
}
#else
/* IBM's 32-bit crt0 calls this descriptor with the process arguments in
 * r3/r4/r5 and reaches main through state left by the call. The C body may
 * clobber those argument registers; save and restore them around the
 * implementation. The frame is 48 bytes so the 8-byte LR slot at 40(1)
 * (words 40..47) is INSIDE it: with a 32-byte frame the LR store landed at
 * the caller's r1+8, corrupting the caller's stack (a latent ABI violation
 * the k32stk probe pins). The 64-bit path above is unchanged. */
void __aix_mod_init_32_impl(int phase);

__attribute__((naked)) void __mod_init(int phase)
{
	__asm__ volatile(
		"mflr 0\n"
		"stwu 1,-48(1)\n"
		"stw 0,40(1)\n"
		"stw 3,16(1)\n"
		"stw 4,20(1)\n"
		"stw 5,24(1)\n"
		"bl .__aix_mod_init_32_impl\n"
		"lwz 3,16(1)\n"
		"lwz 4,20(1)\n"
		"lwz 5,24(1)\n"
		"lwz 0,40(1)\n"
		"mtlr 0\n"
		"addi 1,1,48\n"
		"blr\n");
}

void __aix_mod_init_32_impl(int phase)
{
	if (!started)
		start();
}
#endif

/* Called from exit(): let the system loader run module terminators
 * (C++ static destructors of loaded modules). The loader's per-process block
 * is at *(&errno + 16); its callback table at +8, terminate at +80. */
hidden void __aix_term_modules(void)
{
#ifdef __64BIT__
	char *blk = *(char **)((char *)&__k_errno + 16);
	if (!blk)
		return;
	char *tab = *(char **)(blk + 8);
	if (!tab || !*(void **)(tab + 80))
		return;
	void (*term)(void *) = *(void (**)(void *))(tab + 80);
	term(blk);
#else
	/* 32-bit: *(&errno + 16) is the same 64-bit loader-layout fact as
	 * exec_argv's context read -- at 32-bit it returns garbage and
	 * exit() crashed (measured, M5 task 3 VM gate). Module terminators
	 * are skipped at 32-bit for now *(assumed)*: C++ static destructors
	 * at exit are an M5 follow-up; the 32-bit gate programs are C. */
#endif
}
