/* aixlibc: clang lowers block copies and clears to the AIX millicode names
 * ___memmove64 and ___bzero64. Programs reach the kernel's millicode by
 * absolute address (resolved at link time against the link-only libc), so the
 * run-time libc need not re-export it; inside libc these are plain calls. */
#include <string.h>

void *___memmove64(void *d, const void *s, size_t n)
{
	return memmove(d, s, n);
}

void ___bzero64(void *p, size_t n)
{
	memset(p, 0, n);
}
