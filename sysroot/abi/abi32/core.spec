# 32-bit core ABI facts (M5 task 0). Measured with the 32-bit target against
# the AIX 7.2 TL4 SP2 reference headers (private/sysroot, diff-verified
# against the VM's /usr/include):
#   python3 tools/abicheck.py sysroot/abi/abi32/core.spec -m32 \
#       --sysroot private/sysroot
# These are the width-conditional layouts the 32-bit open headers must encode
# (see docs/abi/abi32.md). Runtime cross-checks: tests/aixemu/progs/k32abi.c.
include <sys/types.h>
include <sys/stat.h>
include <errno.h>
include <fcntl.h>
include <time.h>
include <signal.h>
include <stdio.h>
include <pthread.h>
include <limits.h>
include <pwd.h>
include <grp.h>
sizeof long
sizeof void *
sizeof off_t
sizeof time_t
sizeof pid_t
sizeof uid_t
sizeof mode_t
sizeof size_t
sizeof dev_t
sizeof ino_t
sizeof nlink_t
sizeof struct passwd
offsetof struct passwd pw_name
offsetof struct passwd pw_passwd
offsetof struct passwd pw_uid
offsetof struct passwd pw_gid
offsetof struct passwd pw_gecos
offsetof struct passwd pw_dir
offsetof struct passwd pw_shell
value sizeof(((struct passwd *)0)->pw_name)
value sizeof(((struct passwd *)0)->pw_uid)
sizeof struct group
offsetof struct group gr_name
offsetof struct group gr_passwd
offsetof struct group gr_gid
offsetof struct group gr_mem
value sizeof(((struct group *)0)->gr_gid)
sizeof struct timestruc_t
offsetof struct timestruc_t tv_sec
offsetof struct timestruc_t tv_nsec
value sizeof(((struct timestruc_t *)0)->tv_sec)
value sizeof(((struct timestruc_t *)0)->tv_nsec)
sizeof struct timespec
sizeof struct timeval
sizeof FILE
sizeof pthread_t
sizeof pthread_mutex_t
sizeof pthread_attr_t
sizeof sigset_t
value LONG_MAX
value EINVAL
value ENOENT
value EBADF
value ENOEXEC
value ENOSYS
value O_RDONLY
value O_WRONLY
value O_RDWR
value O_CREAT
value O_EXCL
value O_TRUNC
value O_APPEND
value O_NONBLOCK
value SIGINT
value SIGKILL
value SIGSEGV
value SIGCHLD
value SIGUSR1
value PATH_MAX
value BUFSIZ
value EOF