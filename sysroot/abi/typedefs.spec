# Probe spec; measured against the AIX 7.2 TL4 SP2 reference (private/sysroot). Interface facts only; see docs/PROVENANCE.md.
include <signal.h>
include <sys/select.h>
include <glob.h>
include <regex.h>
include <stdlib.h>
include <spawn.h>
include <semaphore.h>
include <wordexp.h>
include <stdio.h>
include <ucontext.h>
include <sys/time.h>
include <sys/resource.h>
include <sys/uio.h>
include <sys/socket.h>
include <poll.h>
sizeof siginfo_t
alignof siginfo_t
sizeof stack_t
alignof stack_t
sizeof ucontext_t
alignof ucontext_t
sizeof mcontext_t
alignof mcontext_t
sizeof fd_set
alignof fd_set
sizeof glob_t
alignof glob_t
sizeof regex_t
alignof regex_t
sizeof regmatch_t
alignof regmatch_t
sizeof div_t
alignof div_t
sizeof ldiv_t
alignof ldiv_t
sizeof lldiv_t
alignof lldiv_t
sizeof posix_spawnattr_t
alignof posix_spawnattr_t
sizeof posix_spawn_file_actions_t
alignof posix_spawn_file_actions_t
sizeof sem_t
alignof sem_t
sizeof wordexp_t
alignof wordexp_t
sizeof fpos_t
alignof fpos_t
sizeof union sigval
alignof union sigval
sizeof struct timeval
alignof struct timeval
sizeof struct rlimit
alignof struct rlimit
sizeof struct rusage
alignof struct rusage
sizeof struct iovec
alignof struct iovec
sizeof struct msghdr
alignof struct msghdr
sizeof struct cmsghdr
alignof struct cmsghdr
sizeof struct linger
alignof struct linger
sizeof struct pollfd
alignof struct pollfd
sizeof struct itimerval
alignof struct itimerval
sizeof struct timezone
alignof struct timezone
