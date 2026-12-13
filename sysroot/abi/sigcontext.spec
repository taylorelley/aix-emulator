# Probe spec; measured against the AIX 7.2 TL4 SP2 reference (private/sysroot). Interface facts only; see docs/PROVENANCE.md.
include <signal.h>
include <ucontext.h>

include <sys/pseg.h>
sizeof struct sigcontext
sizeof mcontext_t
sizeof ucontext_t
value STKMIN
value STKMINALIGN
value __builtin_offsetof(struct sigcontext, sc_mask)
value __builtin_offsetof(struct sigcontext, sc_uerror)
value __builtin_offsetof(struct sigcontext, sc_jmpbuf)
value __builtin_offsetof(struct sigcontext, sc_jmpbuf.jmp_context.gpr)
value __builtin_offsetof(struct sigcontext, sc_jmpbuf.jmp_context.msr)
value __builtin_offsetof(struct sigcontext, sc_jmpbuf.jmp_context.iar)
value __builtin_offsetof(struct sigcontext, sc_jmpbuf.jmp_context.lr)
value __builtin_offsetof(struct sigcontext, sc_jmpbuf.jmp_context.ctr)
value __builtin_offsetof(struct sigcontext, sc_jmpbuf.jmp_context.cr)
value __builtin_offsetof(struct sigcontext, sc_jmpbuf.jmp_context.xer)
value __builtin_offsetof(struct sigcontext, sc_jmpbuf.jmp_context.fpscr)
value __builtin_offsetof(struct sigcontext, sc_jmpbuf.jmp_context.fpr)
offsetof ucontext_t uc_sigmask
offsetof ucontext_t uc_mcontext
offsetof ucontext_t uc_link
offsetof ucontext_t uc_stack
