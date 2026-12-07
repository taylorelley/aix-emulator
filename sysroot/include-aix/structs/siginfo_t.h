typedef struct {
	int si_signo;
	int si_errno;
	int si_code;
	int si_pid;
	unsigned int si_uid;
	int si_status;
	void * si_addr;
	long si_band;
	union sigval si_value;
	int __si_flags;
	int __pad[3];
} siginfo_t;
