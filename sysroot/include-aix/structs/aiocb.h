struct aiocb {
	int aio_lio_opcode;
	int aio_fildes;
	int aio_word1;
	long aio_offset;
	volatile void * aio_buf;
	long aio_return;
	int aio_errno;
	unsigned long aio_nbytes;
	int aio_reqprio;
	struct sigevent aio_sigevent;
	int aio_word2;
	int aio_fp;
	struct aiocb * aio_handle;
	unsigned int aio_reserved[2];
	long aio_sigev_tid;
};