/* aixlibc: entry points libc exports for its companion libraries only
 * (libiconv.a(shr4_64.o): libc/iconv). Not AIX interfaces; listed in
 * libc/private.exports. */
#include <iconv.h>

iconv_t __aixlibc_iconv_open(const char *to, const char *from) { return iconv_open(to, from); }
size_t __aixlibc_iconv(iconv_t cd, char **in, size_t *inb, char **out, size_t *outb)
{
	return iconv(cd, in, inb, out, outb);
}
int __aixlibc_iconv_close(iconv_t cd) { return iconv_close(cd); }
