/* aixlibc: directory entries from the AIX kernel's getdirent64, whose
 * records are AIX's struct dirent (d_offset, d_ino, d_reclen, d_namlen,
 * d_name; docs/abi/aixemu.md). */
#include <dirent.h>
#include <errno.h>
#include <stddef.h>
#include "__dirent.h"
#include "kernel.h"

struct dirent *readdir(DIR *dir)
{
	struct dirent *de;

	if (dir->buf_pos >= dir->buf_end) {
		long len = __k_getdirent64(dir->fd, dir->buf, sizeof dir->buf);
		if (len <= 0) {
			if (len < 0 && __k_errno != ENOENT) errno = __k_errno;
			return 0;
		}
		dir->buf_end = len;
		dir->buf_pos = 0;
	}
	de = (void *)(dir->buf + dir->buf_pos);
	dir->buf_pos += de->d_reclen;
	dir->tell = de->d_offset;
	return de;
}
