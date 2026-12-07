struct msghdr {
	void * msg_name;
	unsigned int msg_namelen;
	struct iovec * msg_iov;
	int msg_iovlen;
	void * msg_control;
	unsigned int msg_controllen;
	int msg_flags;
};
