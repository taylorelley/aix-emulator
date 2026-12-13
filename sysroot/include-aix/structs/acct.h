struct acct {
	char ac_flag;
	char ac_stat;
	char ac_version;
	char ac_len;
	unsigned int ac_uid;
	unsigned int ac_gid;
	unsigned int ac_tty;
	unsigned long ac_tty64;
	unsigned long ac_wlmkey;
	long ac_btime;
	unsigned short ac_utime;
	unsigned short ac_stime;
	unsigned short ac_etime;
	unsigned short ac_mem;
	unsigned short ac_io;
	unsigned short ac_rw;
	char ac_comm[12];	/* 12 bytes: bound copies by sizeof ac_comm, not
				 * ACCT_COMM (16, musl's struct acct_v3 bound) */
	unsigned long ac_ctime;
	unsigned int ac_ckey;
	int reserved[5];
};