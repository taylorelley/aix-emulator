/* aixlibc: AIX's struct msghdr has no Linux padding; pass it straight on. */
#include <sys/socket.h>
#include "syscall.h"

ssize_t sendmsg(int fd, const struct msghdr *msg, int flags)
{
	return socketcall_cp(sendmsg, fd, msg, flags, 0, 0, 0);
}
