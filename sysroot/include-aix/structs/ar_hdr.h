struct ar_hdr {
	char ar_size[12];
	char ar_nxtmem[12];
	char ar_prvmem[12];
	char ar_date[12];
	char ar_uid[12];
	char ar_gid[12];
	char ar_mode[12];
	char ar_namlen[4];
	union {
		char ar_name[2];
		char ar_fmag[2];
	} _ar_name;
};