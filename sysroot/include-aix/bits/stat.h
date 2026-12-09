#ifdef __64BIT__
/*
 * aixkit: struct stat for 64-bit AIX (replaces musl's arch bits/stat.h).
 * Layout measured against AIX 7.2 TL4 (sysroot/abi/stat.spec); field names
 * as in Go golang.org/x/sys/unix Stat_t and POSIX. Total size 176 bytes.
 * File times use a 16-byte record with a 4-byte signed nanosecond field at
 * offset 8, not struct timespec (whose tv_nsec is a long on LP64).
 */
struct st_timespec {
	time_t tv_sec;
	int tv_nsec;
	int __pad;
};

struct stat {
	dev_t st_dev;
	ino_t st_ino;
	mode_t st_mode;
	nlink_t st_nlink;
	unsigned short st_flag;
	uid_t st_uid;
	gid_t st_gid;
	dev_t st_rdev;
	int st_ssize;
	struct st_timespec st_atim;
	struct st_timespec st_mtim;
	struct st_timespec st_ctim;
	blksize_t st_blksize;
	blkcnt_t st_blocks;
	int st_vfstype;
	unsigned int st_vfs;
	unsigned int st_type;
	unsigned int st_gen;
	unsigned int st_reserved[9];
	unsigned int st_padto_ll;
	off_t st_size;
};

/* AIX names for the nanosecond parts (as AIX defines them for POSIX 2008). */
#define st_atime_n st_atim.tv_nsec
#define st_mtime_n st_mtim.tv_nsec
#define st_ctime_n st_ctim.tv_nsec
#else
/* AIX 32-bit struct stat: measured 116 bytes, st_size at +28 (4 bytes).
 * Source: sysroot/abi/abi32/stat.facts (AIX 7.2 TL4 SP2). */
struct st_timespec {
	time_t tv_sec;
	int tv_nsec;
};

struct stat {
	dev_t st_dev;
	ino_t st_ino;
	mode_t st_mode;
	nlink_t st_nlink;
	unsigned short st_flag;
	uid_t st_uid;
	gid_t st_gid;
	dev_t st_rdev;
	off_t st_size;
	struct st_timespec st_atim;
	struct st_timespec st_mtim;
	struct st_timespec st_ctim;
	blksize_t st_blksize;
	blkcnt_t st_blocks;
	int st_vfstype;
	unsigned int st_vfs;
	unsigned int st_type;
	unsigned int st_gen;
	unsigned int st_reserved[9];
};

#define st_atime_n st_atim.tv_nsec
#define st_mtime_n st_mtim.tv_nsec
#define st_ctime_n st_ctim.tv_nsec

/* statx flavor selectors measured in sysroot/abi/abi32/stat.facts. */
#define STX_NORMAL 0x00
#define STX_64 0x08
#define STX_64X 0x10
#endif
