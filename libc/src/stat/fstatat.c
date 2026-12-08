/* aixlibc: stat through the AIX kernel's statx family, which fills AIX's
 * struct stat directly (docs/abi/aixemu.md: STX_LINK 1 = do not follow). */
#define _BSD_SOURCE
#include <sys/stat.h>
#include <fcntl.h>
#include <errno.h>
#include "syscall.h"
#include "kernel.h"

int __fstatat(int fd, const char *restrict path, struct stat *restrict st, int flag)
{
	int r;
	if ((flag & AT_EMPTY_PATH) && !*path)
		r = __k_fstatx(fd, st, sizeof *st, 0);
	else
		r = __k_statxat(fd, path, st, sizeof *st, flag & AT_SYMLINK_NOFOLLOW ? 1 : 0);
	return r;
}

weak_alias(__fstatat, fstatat);
