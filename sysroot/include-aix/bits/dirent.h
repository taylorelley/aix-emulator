/*
 * aixkit: struct dirent for 64-bit AIX (replaces musl's bits/dirent.h).
 * Field names, order and sizes are AIX facts (measured; tools/structscan.py).
 * AIX has d_offset and d_namlen but no d_type, so _DIRENT_HAVE_D_TYPE is not
 * defined; portable code then falls back to stat().
 */
#define _DIRENT_HAVE_D_RECLEN
#define _DIRENT_HAVE_D_NAMLEN

struct dirent {
	unsigned long d_offset;
	ino_t d_ino;
	unsigned short d_reclen;
	unsigned short d_namlen;
	char d_name[256];
};
