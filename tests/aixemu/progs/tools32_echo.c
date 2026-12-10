/* M5 task 5 (32-bit) execution gate: a kit-built 32-bit EQUIVALENT of AIX's
 * /usr/bin/echo, run under aixemu32 (qemu-ppc Book-A + the 32-bit loader).
 *
 * Why an equivalent and not IBM's binary: the VM's /usr/bin/echo IS 32-bit
 * XCOFF (magic 0x01DF), but it does not run under aixemu32 -- it SIGSEGVs
 * (signal 11) shortly after _getpid, before producing output. That is NOT the
 * isel/Book-A codegen issue (no isel-family instruction in its disassembly,
 * and the fault is SIGSEGV not SIGILL); see the task-5 report for the
 * measurement. This equivalent exercises the same kernel-call path through
 * OUR 32-bit stack.
 *
 * Usage: tools32_echo [STRING]...   Expected: the arguments space-separated
 * followed by a newline (AIX echo semantics). */
#include <unistd.h>

/* The plain string names are now in the open 32-bit libc's export surface (M5
 * task 5 pieces 3+4); this probe still uses only strlen because it needs
 * nothing more, not because the rest are missing. */
extern unsigned long strlen(const char *);

static void outs(const char *s)
{
	unsigned long n = strlen(s);
	if (n && write(1, s, n) != (long)n)
		_exit(1);
}

int main(int argc, char **argv)
{
	for (int i = 1; i < argc; i++) {
		if (i > 1)
			outs(" ");
		outs(argv[i]);
	}
	outs("\n");
	return 0;
}