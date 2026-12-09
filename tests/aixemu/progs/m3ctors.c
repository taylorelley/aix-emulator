/* m3ctors: the C++ runtime hooks __run_initial_ctors / __run_final_dtors
 * (missing-exports plan, Task 1 / wave 2a).
 *
 * Purpose: fsck64 and logredo64 (the JFS2 tools) import both hooks from
 * libc.a(shr_64.o) (usage analysis §2 #10-11; verified on the binaries'
 * loader sections: the hooks sit in their startup pointer tables next to
 * atexit/__crt0v). The hooks run the program's static ctor/dtor tables —
 * the __rtinit entries that -bcdtors/-binitfini links record in the
 * program image (layout facts: libc/src/aix/cxxrt.c header).
 *
 * Checks:
 * - The program carries static ctor/dtor functions (constructor and
 *   destructor attributes: the aixkit -bcdtors emulation collects them
 *   and the link records the __rtinit table). Nothing has run at main
 *   entry: this branch's exec flow does not run __rtinit itself.
 * - __run_initial_ctors() finds the program's table and runs its init
 *   entry: the static ctor has run.
 * - __run_final_dtors() finds the table's fini entry and runs it: the
 *   static dtor has run.
 * - The hooks ignore the caller's argument: IBM's libc takes one context
 *   argument (measured from its disassembly) and the IBM-linked callers
 *   pass their own startup context; a garbage pointer here must behave
 *   exactly like no argument.
 *
 * Build and run (link the archive directly, as for the m3wave1 probe):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/m3ctors.c \
 *       -o /tmp/m3ctors build/libc/libc.a
 *   AIXEMU_LIB=build/libc timeout 30 aixemu/aixemu /tmp/m3ctors
 * RED before cxxrt.c: the -nostdlib link fails — the sysroot's link-only
 * stub libc.a masks the gap under the default link, so add -nostdlib:
 *   build/aixkit/bin/aix-cc -O1 -nostdlib tests/aixemu/progs/m3ctors.c \
 *       build/sysroot/usr/lib/crt0_64.o build/libc/libc.a \
 *       build/sysroot/usr/lib/libgcc.a -o /tmp/m3ctors
 *   -> undefined reference to `__run_initial_ctors' / `__run_final_dtors'
 * and the stub-linked binary fails to load under AIXEMU_LIB=build/libc:
 *   "__run_initial_ctors not exported by libc.a(shr_64.o)".
 */
#include <stdio.h>

/* IBM's __run_initial_ctors takes one context argument; the hooks here
 * ignore it (see the cxxrt.c header), so declare it with the argument
 * and pass a garbage value to prove it is ignored. */
void __run_initial_ctors(void *);
void __run_final_dtors(void);

/* volatile + distinct values: clang's -O1 identically-shaped-function
 * folding otherwise merges a plain "flag = 1" ctor and dtor into one
 * function (observed 2026-12-09: the __sinit wrapper disappears and the
 * link records no init entry). */
static volatile int ctor_ran, dtor_ran;

__attribute__((constructor)) static void ctor(void) { ctor_ran = 1; }
__attribute__((destructor)) static void dtor(void) { dtor_ran = 2; }

static int fails;
static void chk(int ok, const char *what)
{
	if (!ok) {
		printf("FAIL %s\n", what);
		fails++;
	}
}

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);

	/* The exec flow has not run the tables: the hooks are the only
	 * route to them on this branch. */
	chk(!ctor_ran && !dtor_ran, "tables not run before the hooks");

	/* A garbage argument must be ignored (IBM-linked callers pass
	 * their own startup context here). */
	__run_initial_ctors((void *)0xdeadbeefUL);
	chk(ctor_ran, "__run_initial_ctors ran the static ctor");

	__run_final_dtors();
	chk(dtor_ran, "__run_final_dtors ran the static dtor");

	if (fails) {
		printf("FAIL m3ctors (%d)\n", fails);
		return 1;
	}
	printf("OK m3ctors\n");
	return 0;
}
