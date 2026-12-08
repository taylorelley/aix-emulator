/* aixlibc: libiconv.a(shr4_64.o), AIX's iconv library, as a thin layer over
 * the iconv in aixlibc's libc. */
#include <stddef.h>
typedef void *iconv_t;
iconv_t __aixlibc_iconv_open(const char *, const char *);
size_t __aixlibc_iconv(iconv_t, char **, size_t *, char **, size_t *);
int __aixlibc_iconv_close(iconv_t);

iconv_t iconv_open(const char *to, const char *from) { return __aixlibc_iconv_open(to, from); }
size_t iconv(iconv_t cd, char **in, size_t *inb, char **out, size_t *outb)
{
	return __aixlibc_iconv(cd, in, inb, out, outb);
}
int iconv_close(iconv_t cd) { return __aixlibc_iconv_close(cd); }
