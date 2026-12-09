/* aixlibc: clang lowers block copies and clears to the AIX millicode names
 * ___memmove64 and ___bzero64 (64-bit) / ___memmove and ___bzero (32-bit --
 * the 32-bit kernel exports the unsuffixed forms; M5 survey area 2). libc
 * re-exports the kernel's millicode under those names (absolute addresses,
 * for programs).
 *
 * 64-bit: build.sh renames libc's own calls to the private copies below.
 * 32-bit: no rename happens -- binutils 2.47's objcopy corrupts XCOFF32
 * objects on every rewrite (measured, M5 task 3), so libc's own
 * .___memmove/.___bzero references instead resolve against the kernel
 * millicode XO imports, the way IBM's own shr.o uses them. The unsuffixed
 * pair is therefore unused at 32-bit too; it is kept so the two widths
 * stay symmetric and a future objcopy fix can re-enable the rename. */
#include <string.h>

#ifdef __64BIT__
void *__aixlibc_memmove64(void *d, const void *s, size_t n)
{
	return memmove(d, s, n);
}

void __aixlibc_bzero64(void *p, size_t n)
{
	memset(p, 0, n);
}
#else
void *__aixlibc_memmove(void *d, const void *s, size_t n)
{
	return memmove(d, s, n);
}

void __aixlibc_bzero(void *p, size_t n)
{
	memset(p, 0, n);
}
#endif