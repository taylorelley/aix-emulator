/* libpthreads: the crt0 hook chain's imports from the module.
 *
 * docs/abi/crt0-64.md § libpthreads static member init_64.o: init_64.o
 * defines __pth_init_routine = call_pth_init, which calls
 * __pth_init(a, b, (int)c, __pthread); both are imports from
 * libpthreads.a(shr_xpg5_64.o). Linked test binaries do not pull init_64.o
 * automatically (crt0's __pth_init_routine is a common, not an undefined
 * reference), so this probe links init_64.o explicitly and asserts the two
 * imports resolve from the module: the chain call returns, __pth_init is
 * callable, and __pthread is the zeroed blob our v1 provides. Under aixemu
 * the loader does not invoke the chain (usl_exec_init_mods ignores
 * crt0_data), so the observable is import resolution and callability; on
 * the VM crt0's __threads_init fires the hook (VM checklist, and the
 * contracts are *(assumed)* until then -- docs/abi/aixlibc.md §
 * libpthreads.a(shr_xpg5_64.o)).
 *
 * Build and run (init_64.o compiled from the open sysroot source; the
 * module archive linked via -L/-lpthreads so the imports bind from it at
 * run time):
 *   clang --target=powerpc64-ibm-aix -O1 -c \
 *       sysroot/libs/libpthreads.a/init_64.c -o /tmp/init_64.o
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/pth-hooks.c /tmp/init_64.o \
 *       -o /tmp/pth-hooks -Lbuild/libc -lpthreads build/libc/libc.a
 *   AIXEMU_LIB=build/libc timeout 30 aixemu/aixemu /tmp/pth-hooks
 */
extern int printf(const char *, ...);
extern void __pth_init(long, long, int, void *);
extern long __pthread[];
extern void *__pth_init_routine;   /* defined by init_64.o */

int main(void)
{
	int ok = 1;
	/* The chain: init_64.o's call_pth_init(a, b, c) calls
	 * __pth_init(a, b, (int)c, __pthread). crt0's __threads_init calls
	 * the hook this way (docs/abi/crt0-64.md); under aixemu nothing does,
	 * so the probe calls it directly. An unresolved import would make
	 * this call fault instead of returning. */
	void (*hook)(long, long, long) = (void (*)(long, long, long))__pth_init_routine;
	if (hook)
		hook(1, 2, 3);
	else
		ok = 0;
	/* __pth_init itself: a v1 no-op; must be callable. */
	__pth_init(4, 5, 6, (void *)__pthread);
	/* __pthread: our v1 blob is zeroed (16 longs; contents not established
	 * on AIX -- docs/abi/aixlibc.md § libpthreads.a(shr_xpg5_64.o)). */
	for (int i = 0; i < 16; i++)
		ok &= (__pthread[i] == 0);
	printf("%s pth-hooks (hook=%d)\n", ok ? "OK" : "FAIL", hook != 0);
	return ok ? 0 : 1;
}
