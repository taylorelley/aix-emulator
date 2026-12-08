/* aixlibc: included before every libc source file (build.sh -include). */
#ifndef AIXLIBC_PRELUDE_H
#define AIXLIBC_PRELUDE_H
/* environ is the kernel's data symbol, re-exported by libc (as on AIX). */
extern char **__environ __asm__("environ");
/* musl's stdio functions that take a FILE are compiled as __m_<name>; the
 * AIX-facing <name> wrappers are in aix/stdio.c (see aix/stdio.list.h). */
#ifndef AIXLIBC_STDIO_C
#include "rename.h"
#endif
#endif
