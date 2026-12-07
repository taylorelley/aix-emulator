struct shmid_ds {
	struct ipc_perm shm_perm;
	unsigned long shm_segsz;
	int shm_lpid;
	int shm_cpid;
	unsigned long shm_nattch;
	unsigned long shm_cnattch;
	long shm_atime;
	long shm_dtime;
	long shm_ctime;
	unsigned int shm_handle;
	int shm_extshm;
	long shm_pagesize;
	unsigned long shm_lba;
	long shm_reserved0;
	long shm_reserved1;
};
