# 32-bit counterpart of sysroot/abi/alltypes.spec: every typedef in musl
# alltypes, size and alignment, plus the signedness/representation probes.
# These are the opaque sizes bits/alltypes.h.in needs at 32-bit (the 64-bit
# template's constants do NOT transfer) and the pthread object sizes.
# Measure: abicheck.py sysroot/abi/abi32/alltypes.spec -m32 --sysroot private/sysroot
include <sys/types.h>
include <stddef.h>
include <stdint.h>
include <stdarg.h>
include <time.h>
include <signal.h>
include <pthread.h>
include <stdio.h>
include <wchar.h>
include <wctype.h>
include <locale.h>
include <sys/socket.h>
include <sys/uio.h>
include <sched.h>
include <sys/select.h>
include <netinet/in.h>
include <sys/resource.h>
include <sys/stat.h>
include <stdlib.h>
sizeof blkcnt_t
alignof blkcnt_t
sizeof blksize_t
alignof blksize_t
sizeof clockid_t
alignof clockid_t
sizeof clock_t
alignof clock_t
sizeof cnd_t
alignof cnd_t
sizeof dev_t
alignof dev_t
sizeof double_t
alignof double_t
sizeof float_t
alignof float_t
sizeof fsblkcnt_t
alignof fsblkcnt_t
sizeof fsfilcnt_t
alignof fsfilcnt_t
sizeof gid_t
alignof gid_t
sizeof id_t
alignof id_t
sizeof ino_t
alignof ino_t
sizeof int16_t
alignof int16_t
sizeof int32_t
alignof int32_t
sizeof int64_t
alignof int64_t
sizeof int8_t
alignof int8_t
sizeof intmax_t
alignof intmax_t
sizeof intptr_t
alignof intptr_t
sizeof __isoc_va_list
alignof __isoc_va_list
sizeof key_t
alignof key_t
sizeof max_align_t
alignof max_align_t
sizeof mbstate_t
alignof mbstate_t
sizeof mode_t
alignof mode_t
sizeof mtx_t
alignof mtx_t
sizeof nlink_t
alignof nlink_t
sizeof off_t
alignof off_t
sizeof pid_t
alignof pid_t
sizeof pthread_attr_t
alignof pthread_attr_t
sizeof pthread_barrierattr_t
alignof pthread_barrierattr_t
sizeof pthread_barrier_t
alignof pthread_barrier_t
sizeof pthread_condattr_t
alignof pthread_condattr_t
sizeof pthread_cond_t
alignof pthread_cond_t
sizeof pthread_key_t
alignof pthread_key_t
sizeof pthread_mutexattr_t
alignof pthread_mutexattr_t
sizeof pthread_mutex_t
alignof pthread_mutex_t
sizeof pthread_once_t
alignof pthread_once_t
sizeof pthread_rwlockattr_t
alignof pthread_rwlockattr_t
sizeof pthread_rwlock_t
alignof pthread_rwlock_t
sizeof pthread_spinlock_t
alignof pthread_spinlock_t
sizeof pthread_t
alignof pthread_t
sizeof ptrdiff_t
alignof ptrdiff_t
sizeof register_t
alignof register_t
sizeof regoff_t
alignof regoff_t
sizeof sa_family_t
alignof sa_family_t
sizeof sigset_t
alignof sigset_t
sizeof size_t
alignof size_t
sizeof socklen_t
alignof socklen_t
sizeof ssize_t
alignof ssize_t
sizeof suseconds_t
alignof suseconds_t
sizeof timer_t
alignof timer_t
sizeof time_t
alignof time_t
sizeof uid_t
alignof uid_t
sizeof uint16_t
alignof uint16_t
sizeof uint32_t
alignof uint32_t
sizeof u_int64_t
alignof u_int64_t
sizeof uint64_t
alignof uint64_t
sizeof uint8_t
alignof uint8_t
sizeof uintmax_t
alignof uintmax_t
sizeof uintptr_t
alignof uintptr_t
sizeof useconds_t
alignof useconds_t
sizeof va_list
alignof va_list
sizeof wchar_t
alignof wchar_t
sizeof wctype_t
alignof wctype_t
sizeof wint_t
alignof wint_t
# signedness (1 = signed) and representation probes
value ((clock_t)-1 < 0)
value ((wchar_t)-1 < 0)
value ((wint_t)-1 < 0)
value ((wctype_t)-1 < 0)
value ((mode_t)-1 < 0)
value ((nlink_t)-1 < 0)
value ((pid_t)-1 < 0)
value ((uid_t)-1 < 0)
value ((gid_t)-1 < 0)
value ((id_t)-1 < 0)
value ((key_t)-1 < 0)
value ((useconds_t)-1 < 0)
value ((suseconds_t)-1 < 0)
value ((blksize_t)-1 < 0)
value ((blkcnt_t)-1 < 0)
value ((dev_t)-1 < 0)
value ((ino_t)-1 < 0)
value ((off_t)-1 < 0)
value ((time_t)-1 < 0)
value ((socklen_t)-1 < 0)
value ((sa_family_t)-1 < 0)
value ((clockid_t)-1 < 0)
value ((pthread_t)-1 < 0)
value ((pthread_key_t)-1 < 0)
value ((fsblkcnt_t)-1 < 0)
value ((fsfilcnt_t)-1 < 0)
value __builtin_classify_type((timer_t)0)
value __builtin_classify_type((clockid_t)0)
value __builtin_classify_type((pthread_t)0)
value __builtin_types_compatible_p(wctype_t, unsigned int)
value __builtin_types_compatible_p(clock_t, int)
value __builtin_types_compatible_p(blksize_t, long)
value __builtin_types_compatible_p(suseconds_t, int)
value __builtin_types_compatible_p(timer_t, long)
value __builtin_types_compatible_p(sa_family_t, unsigned char)
value __builtin_types_compatible_p(nlink_t, short)
value __builtin_types_compatible_p(dev_t, unsigned long)
value __builtin_types_compatible_p(off_t, long)
value __builtin_types_compatible_p(id_t, unsigned int)
# C representation of the width-4 scalar types (ruling 4: measured, not
# assumed from size). The oracle's time_t/blkcnt_t are int, ino_t unsigned
# int, and every tv_sec is int -- ABI-equivalent to long at 32-bit but a
# different C type; size probes alone cannot see this.
value __builtin_types_compatible_p(time_t, int)
value __builtin_types_compatible_p(ino_t, unsigned int)
value __builtin_types_compatible_p(blkcnt_t, int)
value __builtin_types_compatible_p(__typeof__(((struct timespec *)0)->tv_sec), int)
value __builtin_types_compatible_p(__typeof__(((struct timeval *)0)->tv_sec), int)
value __builtin_types_compatible_p(__typeof__(((struct timestruc_t *)0)->tv_sec), int)