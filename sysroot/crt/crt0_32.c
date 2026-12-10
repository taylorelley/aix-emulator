/*
 * aixkit crt0_32.o — program entry for 32-bit AIX executables.
 *
 * Original implementation of the 32-bit entry contract, measured from the
 * shape of the AIX 7.2 VM's /usr/lib/crt0.o (symbol names, sizes, and call
 * sequence — clean room; no IBM code or text). Structural sibling of
 * crt0_64.c, which encodes the 64-bit contract (docs/abi/crt0-64.md).
 *
 * Measured 32-bit entry contract:
 *   - the loader enters through the __start function descriptor; the process
 *     arguments arrive in r3 (argc), r4 (argv), r5 (envp) — not r14-r16 as
 *     at 64-bit;
 *   - if crt0's _malloc_user_defined_name hook is non-null, store it into
 *     libc's __malloc_user_defined_name;
 *   - store 0x601 into __crt0v (the 32-bit crt0 interface version word);
 *   - store argc into p_xargc and argv into p_xargv (crt0 commons);
 *   - call libc's __mod_init with (argc, argv, envp);
 *   - errno = 0; rc = main(argc, argv, envp);
 *   - if p_xrcfg is non-zero, rc = p_xrc; exit(rc); trap if it returns;
 *   - crt0_data {&p_xargc, __threads_init descriptor, 0,
 *     &__C_runtime_pstartup, 7 zero words} (44 bytes) is published as an
 *     external symbol. The 32-bit crt0 makes NO loader-context store: the
 *     VM's crt0 loads &crt0_data into r31 and never stores it;
 *   - __threads_init (crt0_data+0x04): if __pth_init_routine is null,
 *     return; otherwise call it with this routine's first three arguments
 *     forwarded, then call the non-null _bsd_init_routine,
 *     _xti_tli_init_routine, _nsl_init_routine and
 *     __dce_compat_init_routine in that order.
 *
 * Descriptor calls: at 32-bit every function symbol is a data descriptor
 * {fn, toc, ...} (measured), and clang's indirect call dereferences it
 * (r2 = desc->toc, r11 = desc[2], branch to desc->fn — measured). So a
 * call through a function-pointer value IS the descriptor call the VM's
 * crt0 makes by hand; no asm is needed. libc's __mod_init and the init
 * hooks are such descriptors (measured: libc.a(shr.o) exports __mod_init
 * as a data symbol; libpthreads.a(init.o) defines __pth_init_routine as
 * one).
 *
 * Build: clang --target=powerpc-ibm-aix -O1 -c (no headers required).
 * Status: links and runs on the AIX 7.2 VM (see the task report).
 */

#if defined(__64BIT__) || defined(__powerpc64__)
/* A 64-bit-target build cannot produce a 32-bit crt. Emit an empty stub so
 * a generic crt sweep (tools/mksysroot.sh builds every crt source at
 * 64-bit) stays green; the real object is built at 32-bit width by
 * tools/mkkit.sh and installed under the 32-bit name crt0.o. */
#warning "crt0_32.c: 64-bit target — emitting empty stub (real crt0_32.o is built at 32-bit by tools/mkkit.sh)"
typedef int aixkit_crt0_32_empty;
#else

extern int main(int, char **, char **);
extern void exit(int) __attribute__((__noreturn__));
extern int errno;

/* libc.a(shr.o) exports used by the contract. */
extern int __crt0v;
extern void *__malloc_user_defined_name;

/* libc's __mod_init is exported as a function descriptor (a data symbol),
 * not as a code symbol. */
extern char __mod_init[];

/* Hooks and globals crt0 provides as common symbols, so that a real
 * definition elsewhere (e.g. libpthreads.a(init.o) defines
 * __pth_init_routine) wins. */
#define COMMON __attribute__((__common__))
void *__pth_init_routine COMMON;
void *_bsd_init_routine COMMON;
void *_xti_tli_init_routine COMMON;
void *_nsl_init_routine COMMON;
void *__dce_compat_init_routine COMMON;
void *_malloc_user_defined_name COMMON;
void *__C_runtime_pstartup COMMON;
int p_xargc COMMON;
char **p_xargv COMMON;
int p_xrcfg COMMON;
int p_xrc COMMON;

typedef void pth_hook_fn(long, long, long);
typedef void hook_fn(void);
typedef void init_fn(int, char **, char **);

/* Called back through crt0_data. If no pthread init hook is present nothing
 * else runs; otherwise each non-null hook is called in this order. The
 * pthread hook receives this routine's first three arguments unchanged.
 * Each hook value is a function descriptor (measured). */
static void threads_init(long a, long b, long c)
{
    if (!__pth_init_routine)
        return;
    ((pth_hook_fn *)__pth_init_routine)(a, b, c);
    if (_bsd_init_routine)         ((hook_fn *)_bsd_init_routine)();
    if (_xti_tli_init_routine)     ((hook_fn *)_xti_tli_init_routine)();
    if (_nsl_init_routine)         ((hook_fn *)_nsl_init_routine)();
    if (__dce_compat_init_routine) ((hook_fn *)__dce_compat_init_routine)();
}

#define CRT0_VERSION_32 0x601 /* measured: the VM's crt0 stores 0x601 */

/* Measured layout: 44 bytes; words 4..10 are zero in the non-profiling
 * 32-bit crt0 (the 64-bit gcrt0 layout's monstartup slot is 0x08 here). */
static struct crt0_data {
    int *xargc;              /* 0x00 */
    void *threads_init;      /* 0x04  __threads_init function descriptor */
    void *monstartup;        /* 0x08  profiling crt0 only — measured 0 */
    void **pstartup;         /* 0x0c */
    int pad[7];              /* 0x10..0x2b — measured zero */
} crt0_data = {
    &p_xargc, threads_init, 0, &__C_runtime_pstartup, {0},
};

_Static_assert(__builtin_offsetof(struct crt0_data, pstartup) == 0x0c, "layout");
_Static_assert(sizeof(struct crt0_data) == 0x2c, "layout");

static __attribute__((__noinline__))
void start_c(int argc, char **argv, char **envp)
{
    if (_malloc_user_defined_name)
        __malloc_user_defined_name = _malloc_user_defined_name;
    __crt0v = CRT0_VERSION_32;
    p_xargc = argc;
    p_xargv = argv;

    /* libc's module init (through the __mod_init descriptor).
     * (32-bit makes no loader-context store — measured.) */
    ((init_fn *)(void *)__mod_init)(argc, argv, envp);

    errno = 0;
    int rc = main(argc, argv, envp);
    if (p_xrcfg)
        rc = p_xrc;
    exit(rc);
}

/* Entry point. The loader enters through the __start function descriptor;
 * measured: argc/argv/envp arrive in r3/r4/r5. */
void __start(void)
{
    register int r3 __asm__("r3");
    register char **r4 __asm__("r4");
    register char **r5 __asm__("r5");
    __asm__ volatile("" : "=r"(r3), "=r"(r4), "=r"(r5));
    start_c((int)r3, (char **)r4, (char **)r5);
}

#endif /* 32-bit */