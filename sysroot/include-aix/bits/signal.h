#if defined(_POSIX_SOURCE) || defined(_POSIX_C_SOURCE) \
 || defined(_XOPEN_SOURCE) || defined(_GNU_SOURCE) || defined(_BSD_SOURCE)

#if defined(_XOPEN_SOURCE) || defined(_GNU_SOURCE) || defined(_BSD_SOURCE)
#define MINSIGSTKSZ 4096
#define SIGSTKSZ    10240
#endif

/* AIX machine context (aixkit). Layout measured against AIX 7.2 TL4
 * (sysroot/abi/sigcontext.spec): struct sigcontext 624 bytes with the saved
 * state at offset 48; mcontext_t 576; ucontext_t 688. Fields not needed by
 * known consumers (libunwind) are reserved. */
struct __context64 {
	unsigned long gpr[32];
	unsigned long msr, iar, lr, ctr;
	unsigned int cr, xer, fpscr, fpscrx;
	unsigned long __except[1];
	double fpr[32];
	char __tail[4];
	int __excp_type;
};

typedef struct __jmpbuf {
	struct __context64 jmp_context;
} mcontext_t;

struct sigcontext {
	int sc_onstack;
	sigset_t sc_mask;
	int sc_uerror;
	struct __jmpbuf sc_jmpbuf;
};

struct sigaltstack {
	void *ss_sp;
	int ss_flags;
	size_t ss_size;
};

/* AIX extended context (vector state), pointed to by ucontext_t.__extctx;
 * valid when mstsave msr has __EXTCTX and __extctx_magic == __EXTCTX_MAGIC.
 * Measured: 4096 bytes, vector registers at 16, magic at 4092. */
#define __EXTCTX       0x2000000
#define __EXTCTX_MAGIC 0x45435458
typedef struct { unsigned int __v[4]; } __vmxreg_t;
struct __extctx {
	char __reserved0[16];
	struct { __vmxreg_t __vr[32]; } __vmx;
	char __reserved1[4092 - 16 - 512];
	int __extctx_magic;
} __attribute__((__aligned__(8)));

typedef struct __ucontext {
	int __sc_onstack;
	sigset_t uc_sigmask;
	int __sc_uerror;
	mcontext_t uc_mcontext;
	struct __ucontext *uc_link;
	stack_t uc_stack;
	struct __extctx *__extctx;
	int __extctx_magic;
	int __pad[1];
} ucontext_t;

#define SA_NOCLDSTOP  1U
#define SA_NOCLDWAIT  2U
#define SA_SIGINFO    4U
#define SA_ONSTACK    0x08000000U
#define SA_RESTART    0x10000000U
#define SA_NODEFER    0x40000000U
#define SA_RESETHAND  0x80000000U
#define SA_RESTORER   0x04000000U

#endif

#define SIGHUP    1
#define SIGINT    2
#define SIGQUIT   3
#define SIGILL    4
#define SIGTRAP   5
#define SIGABRT   6
#define SIGIOT    SIGABRT
#define SIGBUS    7
#define SIGFPE    8
#define SIGKILL   9
#define SIGUSR1   10
#define SIGSEGV   11
#define SIGUSR2   12
#define SIGPIPE   13
#define SIGALRM   14
#define SIGTERM   15
#define SIGSTKFLT 16
#define SIGCHLD   17
#define SIGCONT   18
#define SIGSTOP   19
#define SIGTSTP   20
#define SIGTTIN   21
#define SIGTTOU   22
#define SIGURG    23
#define SIGXCPU   24
#define SIGXFSZ   25
#define SIGVTALRM 26
#define SIGPROF   27
#define SIGWINCH  28
#define SIGIO     29
#define SIGPOLL   SIGIO
#define SIGPWR    30
#define SIGSYS    31
#define SIGUNUSED SIGSYS

#define _NSIG 65
