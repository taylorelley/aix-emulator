/* aixlibc: clang lowers block copies and clears to the AIX millicode names
 * ___memmove64 and ___bzero64. libc re-exports the kernel's millicode under
 * those names (absolute addresses, for programs), so build.sh renames libc's
 * own calls to these private copies. */
#include <string.h>

void *__aixlibc_memmove64(void *d, const void *s, size_t n)
{
	return memmove(d, s, n);
}

void __aixlibc_bzero64(void *p, size_t n)
{
	memset(p, 0, n);
}
