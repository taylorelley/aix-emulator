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

/* qemu guest bases (-B) for the width dispatch. 64-bit reserves the low range
 * so the loader can map AIX page 0 + kernel millicode (see aixemu/aixemu). */
#define AIXEMU_GUESTBASE64 "0x100000000000"
#define AIXEMU_GUESTBASE32 "0x10000000"

void aixemu_enter(void *desc, long argc, char **argv, char **envp, void *ctx, void *init);
void kernel_start(long argc, char **argv, char **envp, u64 data_end);
void kernel_report(void);

/* Linux ppc64 signal frame: ucontext.uc_mcontext.regs -> pt_regs. */
#if __SIZEOF_LONG__ == 8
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
#else
/* 32-bit: the Linux ppc ucontext/sigaction layouts differ from ppc64 and are
 * not measured; these reporters are a debugging aid and the M5 gate programs
 * run without faulting, so the handlers are deferred (qemu-ppc still reports
 * fatal signals, and AIXEMU_TRACE=1 logs kernel calls). */
static void install_fault_handlers(void) {}
#endif

/* Read a file's first two bytes (the XCOFF magic), 0 if unreadable. */
static int xcoff_magic(const char *path)
{
	u8 hdr[2] = {0, 0};
	long fd = lsys4(SYS_openat, AT_FDCWD, path, 0, 0);
	if (fd < 0)
		return 0;
	lsys3(SYS_read, fd, hdr, 2);
	lsys1(SYS_close, fd);
	return hdr[0] << 8 | hdr[1];
}

/* Width dispatch (ruling 1): re-exec a guest of the OTHER width under its own
 * emulator -- the 64-bit loader hands 32-bit (0x01DF) guests to aixemu32
 * (qemu-ppc), the 32-bit loader hands 64-bit (0x01F7) guests to aixemu
 * (qemu-ppc64) -- with the same --lib directories, --argv0, program and
 * arguments. A guest matching this loader's width runs in-process. */
static void exec_other_loader(char **pa, const char *const *dirs, char *argv0,
			      const char *qemu, const char *loader, const char *guestbase)
{
	if (!qemu || !loader)
		die("aixemu: cross-width exec needs the emulator/loader paths in the environment "
		    "(run via aixemu/aixemu)");
	static char lib[2048];
	int off = 0;
	lib[0] = 0;
	for (int k = 0; dirs[k] && off < (int)sizeof lib - 1; k++) {
		size_t l = strlen(dirs[k]);
		if (off && off < (int)sizeof lib - 1)
			lib[off++] = ':';
		if (off + (int)l >= (int)sizeof lib)
			break;
		memcpy(lib + off, dirs[k], l);
		off += (int)l;
	}
	lib[off] = 0;
	int nprog = 0;
	while (pa[nprog])
		nprog++;
	char **nv = xalloc(sizeof(char *) * (nprog + 10));
	int k = 0;
	nv[k++] = (char *)qemu;
	nv[k++] = "-B";
	nv[k++] = (char *)guestbase;
	nv[k++] = (char *)loader;
	nv[k++] = "--lib";
	nv[k++] = lib;
	if (argv0) {
		nv[k++] = "--argv0";
		nv[k++] = argv0;
	}
	for (int j = 0; j < nprog; j++)
		nv[k++] = pa[j];
	nv[k] = NULL;
	lsys3(SYS_execve, qemu, nv, host_environ);
	die("aixemu: exec of %s failed", pa[0]);
}

long aixemu_main(void *sp)
{
	/* Linux entry stack: [argc][argv[0]]...[NULL][envp]... in host words
	 * (8 bytes at 64-bit, 4 at 32-bit). */
#if __SIZEOF_LONG__ == 8
	long argc = (long)((u64 *)sp)[0];
	char **argv = (char **)&((u64 *)sp)[1];
#else
	long argc = (long)((u32 *)sp)[0];
	char **argv = (char **)&((u32 *)sp)[1];
#endif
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

	/* Width dispatch (ruling 1): a guest of the OTHER width runs under its
	 * own emulator; a guest matching this loader's width runs in-process
	 * below. 64-bit hands 0x01DF to aixemu32; 32-bit hands 0x01F7 to the
	 * 64-bit loader. */
#if __SIZEOF_LONG__ == 8
	if (xcoff_magic(argv[i]) == 0x01DF)
		exec_other_loader(argv + i, dirs, argv0, getenv_host("AIXEMU_QEMU32"),
				  getenv_host("AIXEMU_LOADER32"), AIXEMU_GUESTBASE32);
#else
	if (xcoff_magic(argv[i]) == 0x01F7)
		exec_other_loader(argv + i, dirs, argv0, getenv_host("AIXEMU_QEMU"),
				  getenv_host("AIXEMU_LOADER"), AIXEMU_GUESTBASE64);
#endif

	install_fault_handlers();
	kernel_setup();
	struct module *exe = load_module(argv[i], 1);

	if (argv0)
		argv[i] = argv0; /* the program's own argv[0] (after exec) */
	extern u64 module_data_end(struct module *);
	extern u64 exec_ctx[];
	kernel_start(argc - i, argv + i, host_environ, module_data_end(exe));
	aixemu_enter((void *)(size_t)module_entry(exe), argc - i, argv + i, host_environ,
		     (void *)exec_ctx, (void *)(size_t)kernel_init_routine());
	return 0;
}
