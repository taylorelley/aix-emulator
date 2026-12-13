# 32-bit counterpart of sysroot/abi/stdio-file.spec: the AIX FILE layout at
# 32-bit (the 64-bit 88-byte layout does NOT transfer) and the _IO* flags.
# Measure: abicheck.py sysroot/abi/abi32/stdio-file.spec -m32 --sysroot private/sysroot
include <stdio.h>
include <sys/types.h>
sizeof FILE
offsetof FILE _ptr
offsetof FILE _cnt
offsetof FILE _base
offsetof FILE _bufendp
offsetof FILE _flag
offsetof FILE _file
offsetof FILE __stdioid
offsetof FILE __newbase
offsetof FILE _lock
value _IOREAD
value _IOWRT
value _IOMYBUF
value _IOEOF
value _IOERR
value _IORW
value _IONOFD
value _IOUNGETC
value _IOCLOSE