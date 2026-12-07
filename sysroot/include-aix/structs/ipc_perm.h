struct ipc_perm {
	unsigned int uid;
	unsigned int gid;
	unsigned int cuid;
	unsigned int cgid;
	unsigned int mode;
	unsigned short seq;
	unsigned short __reserved;
	int key;
};
