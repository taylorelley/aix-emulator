# AIX extended signal context (struct __extctx), RTLD_MEMBER.
include <sys/types.h>
include <signal.h>
include <ucontext.h>
include <dlfcn.h>
sizeof struct __extctx
alignof struct __extctx
offsetof struct __extctx __extctx_magic
offsetof struct __extctx __vmx
value __builtin_offsetof(struct __extctx, __vmx.__vr)
value sizeof(((struct __extctx *)0)->__vmx.__vr)
value __EXTCTX
value __EXTCTX_MAGIC
offsetof ucontext_t __extctx
value RTLD_MEMBER
