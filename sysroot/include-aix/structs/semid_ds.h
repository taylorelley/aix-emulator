struct semid_ds {
	struct ipc_perm sem_perm;
	unsigned int sem_base;
	unsigned short sem_nsems;
	long sem_otime;
	long sem_ctime;
};
