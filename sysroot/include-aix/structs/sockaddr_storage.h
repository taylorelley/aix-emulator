struct sockaddr_storage {
	unsigned char __ss_len;
	unsigned char ss_family;
	char __ss_pad1[6];
	long __ss_align;
	char __ss_pad2[1265];
};
