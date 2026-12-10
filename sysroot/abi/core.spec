# Probe spec; measured against the AIX 7.2 TL4 SP2 reference (private/sysroot). Interface facts only; see docs/PROVENANCE.md.
# Core C/POSIX ABI facts for 64-bit AIX. Grow this file as headers are written.
include <sys/types.h>
include <sys/stat.h>
include <errno.h>
include <fcntl.h>
include <time.h>
include <signal.h>
include <stdio.h>
include <pthread.h>
include <limits.h>
sizeof off_t
sizeof time_t
sizeof pid_t
sizeof uid_t
sizeof mode_t
sizeof size_t
sizeof dev_t
sizeof ino_t
sizeof nlink_t
sizeof struct stat
offsetof struct stat st_dev
offsetof struct stat st_ino
offsetof struct stat st_mode
offsetof struct stat st_nlink
offsetof struct stat st_uid
offsetof struct stat st_size
offsetof struct stat st_mtime
sizeof struct timespec
sizeof FILE
sizeof pthread_t
sizeof pthread_mutex_t
sizeof pthread_attr_t
sizeof sigset_t
value EPERM
value ENOENT
value EINTR
value EAGAIN
value EINVAL
value ENOSYS
value EWOULDBLOCK
value ETIMEDOUT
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
