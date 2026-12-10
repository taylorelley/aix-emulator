/* kpth-fire: does the AIX loader/crt0 fire the __pth_init_routine hook
 * chain at program startup? (VM verification.)
 *
 * Purpose: the pth-hooks probe proved __pth_init/__pthread resolve and are
 * callable on the VM, but left open whether the loader/crt0 path CALLS
 * __pth_init_routine at startup (docs/abi/crt0-64.md: crt0's threads_init
 * calls the hook if non-null; crt0 declares it a COMMON symbol, so a real
 * definition elsewhere takes precedence).
 *
 * Hook definition (variant A, the default build): this probe defines its
 * OWN strong __pth_init_routine as `void *` initialised to the address of
 * my_hook -- exactly the layout IBM's libpthreads.a(init_64.o) uses
 * (`void *__pth_init_routine = (void *)call_pth_init;`, verified by
 * disassembly: the slot holds the function-descriptor address, and the
 * linker patches it into a relocation). The symbol is NEVER referenced in
 * this translation unit: a same-TU reference makes clang emit an extra
 * indirection cell that binds the wrong slot (observed in an earlier
 * revision). my_hook records its arguments and sets a flag; main() prints
 * FIRED/NOT-FIRED. No init_64.o, no -lpthreads.
 *
 * Builds (one source):
 *   A) no pthreads dependency:
 *        build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/kpth-fire.c \
 *            -o /tmp/kpth-fire
 *   B1) with a pthreads import (the program references pthread_create --
 *       address taken, never called -- so the loader must load
 *       libpthreads.a(shr_xpg5_64.o) at startup). Run WITHOUT LIBPATH
 *       first (IBM libpthreads from /usr/lib); retry with
 *       LIBPATH=/tmp/aixkit-lib if the import fails to resolve:
 *        build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/kpth-fire.c \
 *            -DWANT_PTHREADS_IMPORT -lpthreads -o /tmp/kpth-fire-b
 *   B2) definitive cross-check: link IBM's init_64.o and define our own
 *       __pth_init (the executable definition wins over the module's), so
 *       if the chain fires, IBM's call_pth_init calls OUR __pth_init and
 *       sets the flag -- no synthetic hook linkage in the path:
 *        build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/kpth-fire.c \
 *            -DKPTH_INTERCEPT /tmp/init_64.o -lpthreads -o /tmp/kpth-fire-c
 *       (init_64.o: extract first -- host ar cannot read XCOFF, so use the
 *       kit's aix-ar wrapper. Take it from IBM's archive, fetched into
 *       private/vm-ref by vm/fetch-ref.sh: the kit sysroot's
 *       libpthreads.a carries the open init_64.o built from
 *       sysroot/libs/libpthreads.a/init_64.c, not IBM's. From the repo
 *       root, keeping the paths absolute across the cd:
 *        root=$PWD; (cd /tmp && "$root/build/aixkit/bin/aix-ar" x \
 *            "$root/private/vm-ref/libpthreads.a" init_64.o))
 *
 * Never hangs: no threads are created (B1 only takes an address), no I/O
 * beyond one printf. The hook (if fired) runs before main; main only reads
 * flags. Output unbuffered. Expected: a leading FIRED or NOT-FIRED line and
 * "OK kpth-fire (...)", exit 0 either way (both are valid observations).
 */
#include <stdio.h>

static volatile int fired;          /* variant A: hook ran */
static volatile long h_a, h_b, h_c; /* variant A: hook arguments */
#ifdef KPTH_INTERCEPT
static volatile int pth_init_called; /* variant B2: IBM call_pth_init ran */
#endif

#ifndef KPTH_INTERCEPT
static void my_hook(long a, long b, long c)
{
	h_a = a;
	h_b = b;
	h_c = c;
	fired = 1;
}

/* Strong definition of the crt0 hook symbol, IBM init_64.o layout: the
 * slot holds the descriptor address of my_hook. crt0 declares
 * __pth_init_routine COMMON (docs/abi/crt0-64.md); this real definition
 * takes precedence at link time. NOT referenced in this TU (see header).
 * (Variant B2 links IBM's init_64.o, which defines the hook itself --
 * defining it here too would collide, so B2 omits it.) */
void *__pth_init_routine = (void *)my_hook;
#else
/* Variant B2: IBM's init_64.o (linked in) calls __pth_init(a, b, (int)c,
 * &__pthread) through the chain. Our definition wins at link time, so a
 * fired chain lands here. */
extern char __pthread[];
void __pth_init(long a, long b, int c, void *blob)
{
	(void)a;
	(void)b;
	(void)c;
	(void)blob;
	pth_init_called = 1;
}
#endif

#ifdef WANT_PTHREADS_IMPORT
typedef unsigned int pthread_t;
extern int pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
/* Force the pthreads import (loader loads libpthreads.a(shr_xpg5_64.o)
 * at startup). The address is stored, never called. Non-static so the
 * import is recorded even though nothing reads it. */
int (*volatile pfn)(pthread_t *, const void *, void *(*)(void *),
    void *) = pthread_create;
#endif

int main(void)
{
#ifdef KPTH_INTERCEPT
	printf("%s kpth-fire (intercept: fired=%d pth_init=%d a=%ld b=%ld c=%ld)\n",
	       (fired || pth_init_called) ? "FIRED" : "NOT-FIRED", fired,
	       pth_init_called, h_a, h_b, h_c);
#else
	printf("%s kpth-fire (fired=%d a=%ld b=%ld c=%ld)\n",
	       fired ? "FIRED" : "NOT-FIRED", fired, h_a, h_b, h_c);
#endif
	return 0;
}