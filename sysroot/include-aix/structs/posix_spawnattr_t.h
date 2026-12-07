typedef struct {
	short posix_attr_flags;
	int posix_attr_pgroup;
	sigset_t posix_attr_sigmask;
	sigset_t posix_attr_sigdefault;
	int posix_attr_schedpolicy;
	struct { int sched_priority, sched_policy, sched_reserved[6]; } posix_attr_schedparam;
} posix_spawnattr_t;
