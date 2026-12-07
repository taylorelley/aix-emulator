struct msqid_ds {
	struct ipc_perm msg_perm;
	unsigned int msg_first;
	unsigned int msg_last;
	unsigned int msg_cbytes;
	unsigned int msg_qnum;
	unsigned long msg_qbytes;
	int msg_lspid;
	int msg_lrpid;
	long msg_stime;
	long msg_rtime;
	long msg_ctime;
	int msg_rwait;
	int msg_wwait;
	unsigned short msg_reqevents;
};
