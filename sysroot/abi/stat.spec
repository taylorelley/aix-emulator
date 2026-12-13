# Probe spec; measured against the AIX 7.2 TL4 SP2 reference (private/sysroot). Interface facts only; see docs/PROVENANCE.md.
include <sys/stat.h>
sizeof struct stat
offsetof struct stat st_dev
value sizeof(((struct stat *)0)->st_dev)
offsetof struct stat st_ino
value sizeof(((struct stat *)0)->st_ino)
offsetof struct stat st_mode
value sizeof(((struct stat *)0)->st_mode)
offsetof struct stat st_nlink
value sizeof(((struct stat *)0)->st_nlink)
offsetof struct stat st_flag
value sizeof(((struct stat *)0)->st_flag)
offsetof struct stat st_uid
value sizeof(((struct stat *)0)->st_uid)
offsetof struct stat st_gid
value sizeof(((struct stat *)0)->st_gid)
offsetof struct stat st_rdev
value sizeof(((struct stat *)0)->st_rdev)
offsetof struct stat st_ssize
value sizeof(((struct stat *)0)->st_ssize)
offsetof struct stat st_atim
value sizeof(((struct stat *)0)->st_atim)
offsetof struct stat st_mtim
value sizeof(((struct stat *)0)->st_mtim)
offsetof struct stat st_ctim
value sizeof(((struct stat *)0)->st_ctim)
offsetof struct stat st_blksize
value sizeof(((struct stat *)0)->st_blksize)
offsetof struct stat st_blocks
value sizeof(((struct stat *)0)->st_blocks)
offsetof struct stat st_vfstype
value sizeof(((struct stat *)0)->st_vfstype)
offsetof struct stat st_vfs
value sizeof(((struct stat *)0)->st_vfs)
offsetof struct stat st_type
value sizeof(((struct stat *)0)->st_type)
offsetof struct stat st_gen
value sizeof(((struct stat *)0)->st_gen)
offsetof struct stat st_reserved
value sizeof(((struct stat *)0)->st_reserved)
offsetof struct stat st_padto_ll
value sizeof(((struct stat *)0)->st_padto_ll)
offsetof struct stat st_size
value sizeof(((struct stat *)0)->st_size)
value __builtin_offsetof(struct stat, st_atim.tv_nsec) - __builtin_offsetof(struct stat, st_atim)
value sizeof(((struct stat *)0)->st_atim.tv_nsec)
value sizeof(((struct stat *)0)->st_atim)
value ((__typeof__(((struct stat *)0)->st_flag))-1 < 0)
value ((__typeof__(((struct stat *)0)->st_ssize))-1 < 0)
value ((__typeof__(((struct stat *)0)->st_vfstype))-1 < 0)
value ((__typeof__(((struct stat *)0)->st_atim.tv_nsec))-1 < 0)
