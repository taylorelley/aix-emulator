# 32-bit counterpart of sysroot/abi/stat.spec: struct stat at 32-bit. The
# 64-bit layout (176 bytes, split st_ssize + st_padto_ll + 64-bit st_size at
# +164) does NOT transfer: at 32-bit st_size is a plain 4-byte off_t at +28
# and the struct is 116 bytes; large files need statx (STX_64/STX_64X) or
# _LARGE_FILES (st_llsize exists only in the _KERNEL variant of the struct).
# Measure: abicheck.py sysroot/abi/abi32/stat.spec -m32 --sysroot private/sysroot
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
offsetof struct stat st_size
value sizeof(((struct stat *)0)->st_size)
value __builtin_offsetof(struct stat, st_atim.tv_nsec) - __builtin_offsetof(struct stat, st_atim)
value sizeof(((struct stat *)0)->st_atim.tv_nsec)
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
value sizeof(((struct stat *)0)->st_reserved[0])
value __builtin_types_compatible_p(__typeof__(((struct stat *)0)->st_size), off_t)
value ((__typeof__(((struct stat *)0)->st_flag))-1 < 0)
value ((__typeof__(((struct stat *)0)->st_size))-1 < 0)
value ((__typeof__(((struct stat *)0)->st_vfstype))-1 < 0)
value ((__typeof__(((struct stat *)0)->st_atim.tv_nsec))-1 < 0)
value STX_NORMAL
value STX_64
value STX_64X