# Probe spec; measured against the AIX 7.2 TL4 SP2 reference (private/sysroot). Interface facts only; see docs/PROVENANCE.md.
# Static initializers whose bytes must match AIX.
pthread.h pthread_mutex_t PTHREAD_MUTEX_INITIALIZER
pthread.h pthread_cond_t PTHREAD_COND_INITIALIZER
pthread.h pthread_rwlock_t PTHREAD_RWLOCK_INITIALIZER
pthread.h pthread_once_t PTHREAD_ONCE_INIT
