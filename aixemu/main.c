/* aixemu: run a 64-bit AIX (XCOFF64) program on Linux.
 *
 *   aixemu [--lib DIR[:DIR]...]... PROGRAM [ARG]...
 *
 * This loader is a Linux ppc64 (big-endian, ELFv1) program, run by QEMU's
 * user-mode emulator; AIX's 64-bit calling convention is ELFv1's, so the AIX
 * program and its libraries -- the user's own IBM libraries, from --lib
 * directories -- run in-process and call the kernel layer (kernel.c) as plain
 * functions. Environment: AIXEMU_TRACE=1 logs loading and every kernel call;
 * AIXEMU_STRICT=1 stops at the first unimplemented kernel call. */
#include "sys.h"

void aixemu_enter(u64 desc, long argc, char **argv, char **envp, u64 ctx, u64 init);
void kernel_start(long argc, char **argv, char **envp, u64 data_end);
void kernel_report(void);

/* Linux ppc64 signal frame: ucontext.uc_mcontext.regs -> pt_regs. */
static void on_fault(int sig, void *info, void *uc)
{
	u64 *regs = *(u64 **)((u8 *)uc + 168 + 56);
	u64 nip = regs[32], lr = regs[36], dar = regs[41];
	char a[256], b[256];
	module_where(nip, a, sizeof a);
	module_where(lr, b, sizeof b);
	eprintf("aixemu: signal %d at pc %lx (%s), lr %lx (%s), addr %lx\n", sig, nip, a, lr, b,
		*(u64 *)((u8 *)info + 16));
	(void)dar;
	kernel_report();
	/* Default action (AIX contract): the process must die BY the signal --
	 * a waiting parent sees WIFSIGNALED/WTERMSIG=sig -- not exit_group(128+sig)
	 * (an exit status). Restore SIG_DFL for the host signal and re-raise it.
	 * The signal is blocked while this handler runs, so the re-raise is
	 * pending and is delivered when we return; with SIG_DFL restored the
	 * default action then terminates the process. (If the pending re-raise
	 * were somehow not delivered, returning also lets the faulting
	 * instruction re-execute and re-fault, now under SIG_DFL.) We must NOT
	 * exit_group here -- that would report an exit status, not a signal death. */
	u64 dfl[4] = {0, 0, 0, 0}; /* sa_handler = SIG_DFL */
	lsys4(SYS_rt_sigaction, sig, dfl, 0, 8);
	lsys3(250 /* tgkill */, lsys0(SYS_getpid), lsys0(SYS_gettid), sig);
}

static void install_fault_handlers(void)
{
	static const int sigs[] = {4, 5, 7, 8, 11}; /* ILL TRAP BUS FPE SEGV */
	for (size_t i = 0; i < sizeof sigs / sizeof sigs[0]; i++) {
		u64 act[4] = {(u64)on_fault, 4 /* SA_SIGINFO */, 0, 0};
		lsys4(SYS_rt_sigaction, sigs[i], act, 0, 8);
	}
}

long aixemu_main(u64 *sp)
{
	long argc = (long)sp[0];
	char **argv = (char **)&sp[1];
	host_environ = argv + argc + 1;

	static const char *dirs[64];
	int nd = 0, i = 1;
	char *argv0 = NULL;
	for (; i < argc && argv[i][0] == '-'; i++) {
		if (!strcmp(argv[i], "--lib") && i + 1 < argc) {
			/* a colon-separated list, searched in order */
			for (char *d = argv[++i], *c; d && nd < 63; d = c) {
				if ((c = strchr(d, ':')))
					*c++ = 0;
				if (*d)
					dirs[nd++] = d;
			}
		}
		else if (!strcmp(argv[i], "--argv0") && i + 1 < argc)
			argv0 = argv[++i];
		else if (!strcmp(argv[i], "--"))
			{ i++; break; }
		else
			die("usage: aixemu [--lib DIR]... PROGRAM [ARG]...");
	}
	if (i >= argc)
		die("usage: aixemu [--lib DIR]... PROGRAM [ARG]...");
	dirs[nd] = NULL;
	lib_search = dirs;

	install_fault_handlers();
	kernel_setup();
	struct module *exe = load_module(argv[i], 1);

	if (argv0)
		argv[i] = argv0; /* the program's own argv[0] (after exec) */
	extern u64 module_data_end(struct module *);
	extern u64 exec_ctx[];
	kernel_start(argc - i, argv + i, host_environ, module_data_end(exe));
	aixemu_enter(module_entry(exe), argc - i, argv + i, host_environ, (u64)exec_ctx, kernel_init_routine());
	return 0;
}
