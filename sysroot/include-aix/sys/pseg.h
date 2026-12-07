/*
 * aixkit: <sys/pseg.h> subset -- minimum initial stack frame sizes used when
 * locating a signal context on the stack (64-bit values, measured). AIX's
 * version pulls in the signal/errno declarations via <sys/user.h>.
 */
#ifndef _SYS_PSEG_H
#define _SYS_PSEG_H
#include <errno.h>
#include <signal.h>
#define STKMIN      112
#define STKMINALIGN 112
#endif
