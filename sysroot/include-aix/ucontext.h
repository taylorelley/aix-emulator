/* AIX exposes the user-context interface through <sys/ucontext.h>; the AIX
 * reference tree has no standalone <ucontext.h>. This file is a compatibility
 * alias for the POSIX-standard include path (and for our own ABI specs, which
 * measure ucontext_t through <ucontext.h>): it simply pulls in the AIX-native
 * <sys/ucontext.h>, so there is a single source of truth for the four context
 * declarations. See sys/ucontext.h. aixkit.
 */
#ifndef _UCONTEXT_H
#define _UCONTEXT_H
#include <sys/ucontext.h>
#endif