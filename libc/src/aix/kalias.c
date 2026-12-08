/* aixlibc: musl-internal names for calls whose public names are AIX kernel
 * calls re-exported by libc (their musl source files are left out). */
#include <sys/mman.h>
#include <unistd.h>
#include "syscall.h"

off_t __lseek(int fd, off_t off, int whence)
{
	return __syscall_ret(__syscall(SYS_lseek, fd, off, whence));
}

void *__mmap(void *start, size_t len, int prot, int flags, int fd, off_t off)
{
	return (void *)__syscall_ret(__syscall(SYS_mmap, start, len, prot, flags, fd, off));
}

int __munmap(void *start, size_t len)
{
	return __syscall_ret(__syscall(SYS_munmap, start, len));
}

int __madvise(void *addr, size_t len, int advice)
{
	return __syscall_ret(__syscall(SYS_madvise, addr, len, advice));
}

int __mprotect(void *addr, size_t len, int prot)
{
	return __syscall_ret(__syscall(SYS_mprotect, addr, len, prot));
}
