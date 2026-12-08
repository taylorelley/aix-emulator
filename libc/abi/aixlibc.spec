# Facts aixlibc relies on beyond the open headers: AIX layouts that programs
# reach through libc data or AIX-only calls. Measured against the private
# reference sysroot (tools/abicheck.py libc/abi/aixlibc.spec --sysroot private/sysroot).
define _ALL_SOURCE
define _LARGE_FILE_API
include <ctype.h>
include <sys/localedef.h>
include <sys/stat.h>
include <dirent.h>
include <float.h>
include <fpxcp.h>
include <fptrap.h>
include <signal.h>
offsetof _LC_ctype_t min_wc
offsetof _LC_ctype_t max_wc
offsetof _LC_ctype_t upper
offsetof _LC_ctype_t lower
offsetof _LC_ctype_t qmask
offsetof _LC_ctype_t qidx
offsetof _LC_ctype_t nclasses
offsetof _LC_ctype_t classnms
sizeof wchar_t
sizeof _LC_charmap_t
offsetof _LC_charmap_t cm_csname
offsetof _LC_charmap_t cm_mb_cur_max
offsetof _LC_charmap_t cm_mb_cur_min
offsetof _LC_charmap_t cm_max_disp_width
offsetof _LC_charmap_t cm_cstab
sizeof _LC_charmap_objhdl_t
value _ISGRAPH
value _ISALNUM
sizeof struct stat64
sizeof struct stat64x
offsetof struct stat64x st_size
offsetof struct stat64x st_atim
offsetof struct stat64x st_mtim
offsetof struct stat64x st_ctim
offsetof struct stat64x st_blocks
offsetof struct stat64x st_blksize
offsetof struct stat64x st_ino
offsetof struct stat64x st_dev
offsetof struct stat64x st_mode
offsetof struct stat64x st_nlink
offsetof struct stat64x st_flag
offsetof struct stat64x st_uid
offsetof struct stat64x st_gid
offsetof struct stat64x st_rdev
offsetof struct stat64x st_vfstype
value STX_64X
value STX_64
value STX_LINK
value STX_NORMAL
sizeof struct dirent64
offsetof struct dirent64 d_offset
offsetof struct dirent64 d_ino
offsetof struct dirent64 d_reclen
offsetof struct dirent64 d_namlen
offsetof struct dirent64 d_name
value FP_RND_RZ
value FP_RND_RN
value FP_RND_RP
value FP_RND_RM
value FP_INVALID
value FP_OVERFLOW
value FP_UNDERFLOW
value FP_DIV_BY_ZERO
value FP_INEXACT
value sizeof(fpflag_t)
value sizeof(struct sigvec)
offsetof struct sigvec sv_mask
offsetof struct sigvec sv_flags
value TRP_INVALID
value TRP_OVERFLOW
value TRP_UNDERFLOW
value TRP_DIV_BY_ZERO
value TRP_INEXACT
value FP_TRAP_OFF
value FP_TRAP_SYNC
value FP_TRAP_UNIMPL
value FP_TRAP_ERROR
