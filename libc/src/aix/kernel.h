/* aixlibc: AIX kernel calls, imported from /unix (libc/unix.imp).
 *
 * Declared under their kernel names with asm labels, so they never clash
 * with libc's own declarations of the same names. Contracts are in
 * docs/abi/aixemu.md and docs/abi/aixlibc.md. A kernel call returns -1 and
 * sets errno on failure (the kernel writes the thread's errno, which is the
 * /unix data symbol `errno` for the main thread). */
#ifndef AIXLIBC_KERNEL_H
#define AIXLIBC_KERNEL_H

#define K(ret, name, args) ret __k_##name args __asm__(#name)

extern int __k_errno __asm__("errno");

K(long, kread, (int, void *, long));
K(long, kwrite, (int, const void *, long));
K(long, kreadv, (int, const void *, int));
K(long, kwritev, (int, const void *, int));
K(long, kpread, (int, void *, long, long));
K(long, kpwrite, (int, const void *, long, long));
K(int, kopen, (const char *, int, int));
K(int, kopenxat, (int, const char *, int, int, long));
K(int, close, (int));
K(long, klseek, (int, long, int, long *));
K(long, kfcntl, (int, int, long));
K(int, kioctl, (int, long, void *, void *));
K(int, statx, (const char *, void *, int, int));
K(int, fstatx, (int, void *, int, int));
K(int, statxat, (int, const char *, void *, int, int));
K(long, getdirent64, (int, void *, long));
K(int, access, (const char *, int));
K(int, faccessat, (int, const char *, int, int));
K(long, readlink, (const char *, char *, long));
K(long, readlinkat, (int, const char *, char *, long));
K(int, chdir, (const char *));
K(int, fchdir, (int));
K(int, umask, (int));
K(int, unlink, (const char *));
K(int, unlinkat, (int, const char *, int));
K(int, rmdir, (const char *));
K(int, mkdir, (const char *, int));
K(int, mkdirat, (int, const char *, int));
K(int, rename, (const char *, const char *));
K(int, renameat, (int, const char *, int, const char *));
K(int, link, (const char *, const char *));
K(int, linkat, (int, const char *, int, const char *, int));
K(int, symlink, (const char *, const char *));
K(int, symlinkat, (const char *, int, const char *));
K(int, chmod, (const char *, int));
K(int, fchmod, (int, int));
K(int, fchmodat, (int, const char *, int, int));
K(int, chown, (const char *, int, int));
K(int, lchown, (const char *, int, int));
K(int, fchown, (int, int, int));
K(int, fchownat, (int, const char *, int, int, int));
K(int, truncate, (const char *, long));
K(int, ftruncate, (int, long));
K(int, fsync, (int));
K(int, pipe, (int *));
K(int, uname, (void *));
K(void, sync, (void));

K(int, _getpid, (void));
K(int, _getppid, (void));
K(int, getuidx, (int));
K(int, getgidx, (int));
K(int, setuidx, (int, int));
K(int, setgidx, (int, int));
K(int, getgroups, (int, void *));
K(int, setgroups, (int, void *));
K(int, _setpgid, (int, int));
K(int, _getpgrp, (void));
K(int, kgetpgidx, (int));
K(int, _setsid, (void));
K(int, kgetsidx, (int));
K(int, kill, (int, int));
K(void, _exit, (int));
K(int, kfork, (void));
K(int, execve, (const char *, char *const *, char *const *));
K(int, kwaitpid, (int *, int, int, void *, void *));
K(void *, sbrk, (long));
K(int, _sigaction, (int, const void *, void *));
K(int, sigprocmask, (int, const void *, void *));
K(int, _sigsuspend, (const void *));
K(int, _sigpending, (void *));
K(int, sigaltstack, (const void *, void *));
K(int, incinterval, (int, const void *, void *));
K(int, _nsleep, (const void *, void *));
K(int, _poll, (void *, unsigned long, long));
K(int, _select, (unsigned long, void *, void *, void *, void *));
K(void *, mmap, (void *, long, int, int, int, long));
K(int, munmap, (void *, long));
K(int, mprotect, (void *, long, int));
K(int, madvise, (void *, long, int));
K(int, msync, (void *, long, int));
K(int, yield, (void));
K(long, times, (void *));
K(int, getrlimit64, (int, void *));
K(int, setrlimit64, (int, const void *));
K(int, gethostname, (char *, int));
K(int, getdomainname, (char *, int));
K(int, utimensat, (int, const char *, const void *, int));

K(int, __semop, (int, void *, unsigned long));
K(long, _thread_self, (void));

K(int, socket, (int, int, int));
K(int, socketpair, (int, int, int, int *));
K(int, bind, (int, const void *, unsigned));
K(int, listen, (int, int));
K(int, shutdown, (int, int));
K(int, setsockopt, (int, int, int, const void *, unsigned));
K(int, getsockopt, (int, int, int, void *, unsigned *));
K(int, connext, (int, const void *, unsigned));
K(int, accept1, (int, void *, unsigned *));
K(int, ngetsockname, (int, void *, unsigned *));
K(int, ngetpeername, (int, void *, unsigned *));
K(long, _esend, (int, const void *, long, int));
K(long, _erecv, (int, void *, long, int));
K(long, _esendto, (int, const void *, long, int, const void *, unsigned));
K(long, _enrecvfrom, (int, void *, long, int, void *, unsigned *));
K(long, _esendmsg, (int, const void *, int));
K(long, _enrecvmsg, (int, void *, int));

/* Kernel data (re-exported by libc, as on AIX). */
extern char **__k_environ __asm__("environ");
extern char __k_system_configuration[] __asm__("_system_configuration");
extern unsigned long __k_system_TB_config[] __asm__("_system_TB_config");

#undef K
#endif
