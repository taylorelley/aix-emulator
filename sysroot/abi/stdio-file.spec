# Probe spec; measured against the AIX 7.2 TL4 SP2 reference (private/sysroot). Interface facts only; see docs/PROVENANCE.md.
# AIX FILE fields/flags and procinfo (used directly by portable code, e.g. gnulib).
include <stdio.h>
include <sys/types.h>
include <procinfo.h>
sizeof FILE
offsetof FILE _ptr
offsetof FILE _base
offsetof FILE _bufendp
offsetof FILE _cnt
offsetof FILE _file
offsetof FILE _flag
value _IOREAD
value _IOWRT
value _IOMYBUF
value _IOEOF
value _IOERR
value _IORW
value _IONOFD
value _IOUNGETC
value _IOCLOSE
sizeof struct procentry64
alignof struct procentry64
offsetof struct procentry64 pi_pid
offsetof struct procentry64 pi_comm
value sizeof(((struct procentry64 *)0)->pi_comm)
