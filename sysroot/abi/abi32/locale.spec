# 32-bit locale object layouts (M5 task 3 measurement, formalized M5 task 6).
# AIX's <ctype.h>/<stdlib.h> macros compiled into programs read the current
# LC_CTYPE and CHARMAP objects through the handles __lc_ctype/__lc_charmap
# (sys/localedef.h). libc/src/aix/locale.c mirrors these layouts at 32-bit
# (the 64-bit sizes 144/160 do NOT transfer). Measured with:
#   python3 tools/abicheck.py sysroot/abi/abi32/locale.spec -m32 \
#       --sysroot private/sysroot
include <sys/localedef.h>
sizeof _LC_ctype_t
sizeof _LC_charmap_t
offsetof _LC_ctype_t min_wc
offsetof _LC_ctype_t max_wc
offsetof _LC_ctype_t upper
offsetof _LC_ctype_t lower
offsetof _LC_ctype_t mask
offsetof _LC_ctype_t qmask
offsetof _LC_ctype_t qidx
offsetof _LC_ctype_t nclasses
offsetof _LC_charmap_t cm_csname
offsetof _LC_charmap_t cm_mb_cur_max
offsetof _LC_charmap_t cm_mb_cur_min
offsetof _LC_charmap_t cm_max_disp_width
offsetof _LC_charmap_t cm_cstab
