struct flock {
	short l_type;
	short l_whence;
	unsigned int l_sysid;
	int l_pid;
	int l_vfs;
	long l_start;
	long l_len;
};
