#ifndef	_SYS_STATFS_H
#define	_SYS_STATFS_H

#ifdef __cplusplus
extern "C" {
#endif

#include <features.h>
#include <stdint.h>

#include <sys/statvfs.h>

typedef struct __fsid_t {
	int __val[2];
} fsid_t;

/* AIX 64-bit fs id type for statfs.f_fsid (on AIX: sys/types.h). Both
 * branches are 16 bytes; the 64-bit branch is the one this tree uses.
 * (aixkit, sysroot/include-aix/sys/statfs.h — overlay copy.) */
typedef struct fsid64_t {
#if defined(_ALL_SOURCE) && (defined(__64BIT__) || defined(_LONG_LONG))
	uint64_t val[2];
#else /* _ALL_SOURCE */
	uint32_t __val[4];
#endif /* _ALL_SOURCE */
} fsid64_t;

#include <bits/statfs.h>

int statfs (const char *, struct statfs *);
int fstatfs (int, struct statfs *);

#if defined(_LARGEFILE64_SOURCE)
#define statfs64 statfs
#define fstatfs64 fstatfs
#define fsblkcnt64_t fsblkcnt_t
#define fsfilcnt64_t fsfilcnt_t
#endif

#ifdef __cplusplus
}
#endif

#endif
