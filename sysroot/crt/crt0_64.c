/*
 * aixkit crt0_64.o — program entry for 64-bit AIX executables.
 *
 * Original implementation of the entry contract recorded in
 * docs/abi/crt0-64.md. Status: links; NOT yet verified on a running AIX.
 *
 * Build: clang --target=powerpc64-ibm-aix -O1 -c (no headers required).
 */

extern int main(int, char **, char **);
extern void exit(int) __attribute__((__noreturn__));
extern long write(int, const void *, unsigned long);

/* libc.a(shr_64.o) exports used by the contract. */
extern int __crt0v;
extern int __n_pthreads;
extern void __mod_init(void);           /* passed by address only */
extern void *__malloc_user_defined_name;
extern int errno;

/* Hooks and globals crt0 provides as common symbols, so that a real definition
 * elsewhere (e.g. libpthreads.a(init_64.o) defines __pth_init_routine) wins. */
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

typedef void hook_fn(void);
typedef void pth_hook_fn(long, long, long);

/* Called back through crt0_data. If no pthread init hook is present nothing
 * else runs; otherwise each non-null hook is called in this order. The
 * pthread hook receives this routine's first three arguments unchanged. */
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

/* Diagnostic callback in crt0_data. IBM's version prints a message-catalog
 * text; this one reports the message number only. */
static void crt0msg(int msgno)
{
    char buf[] = "crt0: runtime message 0000000000\n";
    char *p = buf + 31;
    unsigned v = (unsigned)msgno;
    do { *p-- = (char)('0' + v % 10); v /= 10; } while (v && p > buf + 21);
    write(2, buf, sizeof buf - 1);
}

#define CRT0_VERSION 0x06010000

static struct crt0_data {
    int *xargc;                  /* 0x00 */
    pth_hook_fn *threads_init;   /* 0x08 */
    void **pstartup;             /* 0x10 */
    void *monstartup;            /* 0x18  profiling crt0 only */
    void (*msg)(int);            /* 0x20 */
    int profiling;               /* 0x28  1 in the profiling crt0 */
    int pad0;
    char reserved[0x20];         /* 0x30 */
    int version;                 /* 0x50 */
    int pad1;
    void (*exit_fn)(int);        /* 0x58 */
    void *mondata;               /* 0x60  profiling crt0 only */
} crt0_data = {
    &p_xargc, threads_init, &__C_runtime_pstartup, 0, crt0msg, 0, 0, {0},
    CRT0_VERSION, 0, exit, 0,
};

_Static_assert(__builtin_offsetof(struct crt0_data, msg) == 0x20, "layout");
_Static_assert(__builtin_offsetof(struct crt0_data, version) == 0x50, "layout");
_Static_assert(__builtin_offsetof(struct crt0_data, exit_fn) == 0x58, "layout");
_Static_assert(sizeof(struct crt0_data) == 0x68, "layout");

typedef void init_fn(char *ctx, int *n_pthreads, void *mod_init,
                     void *malloc_name, struct crt0_data *data);

static __attribute__((__noinline__, __noreturn__))
void start_c(int argc, char **argv, char **envp, char *ctx, init_fn *init)
{
    if (_malloc_user_defined_name)
        __malloc_user_defined_name = _malloc_user_defined_name;
    __crt0v = CRT0_VERSION;
    p_xargc = argc;
    p_xargv = argv;
    *(struct crt0_data **)(*(char **)(ctx + 288) + 24) = &crt0_data;

    init(ctx, &__n_pthreads, (void *)__mod_init, _malloc_user_defined_name, &crt0_data);

    errno = 0;
    int rc = main(argc, argv, envp);
    if (p_xrcfg)
        rc = p_xrc;
    exit(rc);
}

/* Entry point. The exec loader passes the process state in non-volatile
 * registers: r14 argc, r15 argv, r16 envp, r18 loader context, r19 init routine. */
void __start(void)
{
    register long r14 __asm__("r14");
    register long r15 __asm__("r15");
    register long r16 __asm__("r16");
    register long r18 __asm__("r18");
    register long r19 __asm__("r19");
    __asm__ volatile("" : "=r"(r14), "=r"(r15), "=r"(r16), "=r"(r18), "=r"(r19));
    start_c((int)r14, (char **)r15, (char **)r16, (char *)r18, (init_fn *)r19);
}
