/*
 * aixkit: <sys/ldr.h> subset -- loadquery() and struct ld_info, as used by
 * portable code to enumerate loaded modules on AIX (e.g. OpenSSL's dladdr
 * emulation). Layout measured against AIX 7.2 TL4 (64-bit): 56 bytes;
 * filename (then member name) is a NUL-terminated string at offset 48.
 * Prototype per IBM's public loadquery documentation.
 */
#ifndef _SYS_LDR_H
#define _SYS_LDR_H
#include <sys/types.h>

#define L_GETMESSAGES 1
#define L_GETINFO     2
#define L_GETLIBPATH  3
#define L_GETXINFO    8

struct ld_info {
	unsigned int ldinfo_next;     /* offset of next entry, 0 for last */
	unsigned int ldinfo_flags;
	union {
		int _ldinfo_fd;
		void *_ldinfo_fp;
	} _file;
	void *ldinfo_textorg;
	unsigned long ldinfo_textsize;
	void *ldinfo_dataorg;
	unsigned long ldinfo_datasize;
	char ldinfo_filename[2];
};
#define ldinfo_fd _file._ldinfo_fd
#define ldinfo_fp _file._ldinfo_fp

int loadquery(int, void *, unsigned int);
#endif
