# 32-bit AIX setjmp buffer layout (M5 task 1). Measured on the AIX 7.2 TL4
# SP2 VM with a 32-bit probe linked against IBM libc, then reproduced through
# the reference headers:
#   python3 tools/abicheck.py sysroot/abi/abi32/setjmp.spec -m32 \
#       --sysroot private/sysroot
include <setjmp.h>
sizeof jmp_buf
alignof jmp_buf