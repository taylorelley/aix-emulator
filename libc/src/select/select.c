/* aixlibc: select through the AIX kernel's _select, which takes AIX's
 * struct timeval and the plain descriptor count as its first argument. */
#include <sys/select.h>
#include <sys/time.h>
#include <errno.h>
#include "syscall.h"
#include "kernel.h"

int select(int n, fd_set *restrict rfds, fd_set *restrict wfds, fd_set *restrict efds, struct timeval *restrict tv)
{
	int r = __k__select(n, rfds, wfds, efds, tv);
	return r;
}

weak_alias(select, __fd_select);
