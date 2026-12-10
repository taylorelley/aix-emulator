/* AIX exposes the user-context interface through <sys/ucontext.h>, and AIX
 * itself ships <ucontext.h> as a thin alias for it (guard _H_UCONTEXT). This
 * file mirrors AIX: it simply pulls in the AIX-native <sys/ucontext.h>, so
 * there is a single source of truth for the four context declarations. Our ABI
 * specs measure ucontext_t through <ucontext.h>, exactly as AIX code would.
 * See sys/ucontext.h. aixkit.
 */
#ifndef _H_UCONTEXT
#define _H_UCONTEXT
#include <sys/ucontext.h>
#endif
