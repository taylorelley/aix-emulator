/*
 * libpthreads.a(init_64.o) — static member. Registers the pthread init hook
 * that crt0's threads_init forwards its arguments to.
 * Original implementation of the contract in docs/abi/crt0-64.md.
 */
extern void __pth_init(long, long, int, void *);
extern char __pthread[];

static void call_pth_init(long a, long b, long c)
{
    __pth_init(a, b, (int)c, __pthread);
}

void *__pth_init_routine = (void *)call_pth_init;
