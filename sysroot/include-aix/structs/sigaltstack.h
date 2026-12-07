struct sigaltstack {
	void * ss_sp;
	unsigned long ss_size;
	int ss_flags;
	int __pad[4];
};
