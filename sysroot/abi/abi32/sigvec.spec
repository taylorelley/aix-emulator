# 32-bit sigvec layout (M5 task 3 measurement, formalized M5 task 6). The
# AIX 7.2 reference headers (private/sysroot) declare struct sigvec in
# sys/signal.h; the 32-bit size/offsets below are what libc/src/aix/compat.c
# asserts and what a 32-bit program compiled with the AIX headers sees:
#   python3 tools/abicheck.py sysroot/abi/abi32/sigvec.spec -m32 \
#       --sysroot private/sysroot
# 64-bit counterpart: 16 bytes (handler 8, sv_mask @8, sv_flags @12) --
# the 32-bit shape does NOT transfer.
include <sys/signal.h>
sizeof struct sigvec
offsetof struct sigvec sv_handler
offsetof struct sigvec sv_mask
offsetof struct sigvec sv_flags
