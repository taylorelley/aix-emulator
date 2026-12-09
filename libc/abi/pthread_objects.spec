# Facts libpthreads relies on: AIX pthread object layouts and static-initializer
# flag words, as declared by the AIX 7.2 <pthread.h> / <sys/types.h>. Measured
# against the private reference sysroot:
#   tools/abicheck.py libc/abi/pthread_objects.spec --sysroot private/sysroot
# The flag-word probes evaluate the *_INITIALIZER macros themselves, so the
# committed facts pin both the flag value and the word index that carries it.
define _ALL_SOURCE
define _THREAD_SAFE
include <pthread.h>
sizeof pthread_mutex_t
offsetof pthread_mutex_t __mt_word
sizeof pthread_cond_t
offsetof pthread_cond_t __cv_word
sizeof pthread_rwlock_t
offsetof pthread_rwlock_t __rw_word
sizeof pthread_barrier_t
offsetof pthread_barrier_t __br_word
sizeof pthread_once_t
offsetof pthread_once_t __on_word
sizeof pthread_spinlock_t
offsetof pthread_spinlock_t __sp_word
sizeof pthread_attr_t
sizeof pthread_t
value _PTH_FLAGS_INIT
value _PTH_FLAGS_INIT64
value ((pthread_mutex_t)PTHREAD_MUTEX_INITIALIZER).__mt_word[1]
value ((pthread_cond_t)PTHREAD_COND_INITIALIZER).__cv_word[4]
value ((pthread_rwlock_t)PTHREAD_RWLOCK_INITIALIZER).__rw_word[0]
value ((pthread_once_t)PTHREAD_ONCE_INIT).__on_word[5]
