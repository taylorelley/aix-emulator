/* M7-a regression gate: the Phase-2 library remainder + ucontext exposure
 * (Task 4 deliverables). Two things that must keep working together:
 *
 *  1. -lcrypt links and crypt() resolves and runs. The libcrypt.a stub archive
 *     (sysroot/libs/libcrypt.a) satisfies -lcrypt; crypt() itself is provided
 *     by libc.a (IBM's libc.a exports it too -- the libcrypt decomposition in
 *     docs/abi/aixlibc.md). aixlibc has NO runtime libcrypt module, so the
 *     archive must stay remainder-only (_valid_crypted, getpass_auto): if it
 *     re-exported crypt, the linker would bind crypt to libcrypt.a and the
 *     program would fail at run time with "cannot find libcrypt.a". A non-NULL
 *     salted hash proves the -lcrypt + libc.a link/run path end to end.
 *
 *  2. <ucontext.h> (the AIX thin alias for <sys/ucontext.h>, guard _H_UCONTEXT)
 *     exposes the four context functions against ucontext_t. getcontext() is an
 *     ENOSYS stub (libc/src/aix/context.c, contract *(assumed)* -- the register/
 *     vector save contract is undocumented), so it returns -1 and sets
 *     errno = ENOSYS rather than being left unresolved.
 *
 * Build and run (the kit aix-cc against the refreshed kit; run on the open
 * libc, which supplies the real crypt and the getcontext stub):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/crypt-ucontext.c \
 *       -lcrypt -o /tmp/crypt-ucontext
 *   AIXEMU_LIB=build/libc timeout 60 aixemu/aixemu /tmp/crypt-ucontext
 */
#include <stdio.h>
#include <errno.h>
#include <unistd.h>     /* crypt() */
#include <ucontext.h>   /* AIX alias -> <sys/ucontext.h>: getcontext + ucontext_t */

int main(void)
{
	/* crypt(): real implementation from libc.a; -lcrypt is satisfied by the
	 * libcrypt.a stub archive. Non-NULL, non-empty => link + run resolved. */
	char *c = crypt("test", "ab");
	int crypt_ok = (c != NULL && c[0] != '\0');

	/* getcontext(): ENOSYS stub -- returns -1 and sets errno = ENOSYS. */
	ucontext_t uc;
	errno = 0;
	int r = getcontext(&uc);
	int uc_ok = (r == -1 && errno == ENOSYS);

	printf("crypt=%s ok=%d | getcontext rc=%d errno=%d ENOSYS=%d ok=%d\n",
	       c ? c : "(null)", crypt_ok, r, errno, ENOSYS, uc_ok);
	return (crypt_ok && uc_ok) ? 0 : 1;
}