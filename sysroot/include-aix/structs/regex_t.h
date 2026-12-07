typedef struct {
	unsigned long re_nsub;
	void * re_comp;
	int re_cflags;
	unsigned long re_erroff;
	unsigned long re_len;
	unsigned int re_ucoll[2];
	void * re_lsub[24];
	void * re_esub[24];
	unsigned char * re_map;
	int __maxsub;
	void * __unused[34];
} regex_t;
