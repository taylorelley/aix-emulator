/* aixlibc: ENOSYS stubs for the HANDOFF-named zero-usage families
 * (missing-exports plan, Task 6).
 *
 * Who imports them: nobody in private/ (64-bit). The usage analysis
 * §5.2 found the 7 utmp/utmpx `_r' names (getutent_r, getutid_r,
 * getutline_r, getutxent_r, getutxid_r, getutxline_r, utmpname_r) and
 * the 3 getuinfo* names (getuinfo, getuinfo_r, getuinfox) to be
 * zero-usage in 64-bit — the non-`_r' variants are already provided by
 * this libc — and 32-bit-relevant only (§5.6). The HANDOFF lists them
 * as next-up; TODO #4 explicitly allows ENOSYS or empty stubs where
 * behaviour is undocumented, so any future binary that does import
 * them at least loads. The other ~1500 zero-usage names stay
 * unexported — the analysis's documented decision: the missing list
 * measures AIX's export surface, not demand.
 *
 * Signatures: the utmp `_r' family per AIX 7.2's <utmp.h> and
 * <utmpx.h> (private reference; the ! _NO_PROTO prototype sections —
 * the open sysroot carries neither header, so they are hand-declared
 * here). The structs are opaque pointers in this stub file (the stubs
 * never touch them). utmpname_r: the POSIX 1003.4a Draft 7 form (int)
 * — the header's _AIX32_THREADS branch declares it void; *(assumed)*:
 * 64-bit uses the int form (and the stub ignores the return-type
 * difference either way: it returns -1). The getuinfo* names are
 * declared in no header at all (internal imports) — guess-free `void'
 * parameter forms, as for the other undeclared names in this branch.
 *
 * *(assumed)* behaviour: -1 with errno ENOSYS for every name (the
 * wave-1 _B1_load convention); no utmp/utmpx state is touched (the
 * stubs own no data), and the output parameters are left untouched.
 */
#include <errno.h>

/* Opaque per the private headers; pointer-only use here. */
struct utmp;
struct _utmp_data;
struct utmpx;
struct utmpx_data;

/* Hand-declared per AIX 7.2 <utmp.h>/<utmpx.h> (private reference;
 * see header). */
int getutent_r(struct utmp **, struct _utmp_data *);
int getutid_r(const struct utmp *, struct utmp **, struct _utmp_data *);
int getutline_r(const struct utmp *, struct utmp **, struct _utmp_data *);
int utmpname_r(char *, struct _utmp_data *);
int getutxent_r(struct utmpx **, struct utmpx_data *);
int getutxid_r(const struct utmpx *, struct utmpx **, struct utmpx_data *);
int getutxline_r(const struct utmpx *, struct utmpx **, struct utmpx_data *);
/* Declared in no header (internal imports; guess-free void form). */
int getuinfo(void);
int getuinfo_r(void);
int getuinfox(void);

int getutent_r(struct utmp **utmp, struct _utmp_data *utmp_data)
{
	(void)utmp;
	(void)utmp_data;
	errno = ENOSYS;
	return -1;
}

int getutid_r(const struct utmp *utent, struct utmp **utmp,
    struct _utmp_data *utmp_data)
{
	(void)utent;
	(void)utmp;
	(void)utmp_data;
	errno = ENOSYS;
	return -1;
}

int getutline_r(const struct utmp *utent, struct utmp **utmp,
    struct _utmp_data *utmp_data)
{
	(void)utent;
	(void)utmp;
	(void)utmp_data;
	errno = ENOSYS;
	return -1;
}

int utmpname_r(char *newfile, struct _utmp_data *utmp_data)
{
	(void)newfile;
	(void)utmp_data;
	errno = ENOSYS;
	return -1;
}

int getutxent_r(struct utmpx **utmpx, struct utmpx_data *utmp_data)
{
	(void)utmpx;
	(void)utmp_data;
	errno = ENOSYS;
	return -1;
}

int getutxid_r(const struct utmpx *utent, struct utmpx **utmpx,
    struct utmpx_data *utmp_data)
{
	(void)utent;
	(void)utmpx;
	(void)utmp_data;
	errno = ENOSYS;
	return -1;
}

int getutxline_r(const struct utmpx *utent, struct utmpx **utmpx,
    struct utmpx_data *utmp_data)
{
	(void)utent;
	(void)utmpx;
	(void)utmp_data;
	errno = ENOSYS;
	return -1;
}

int getuinfo(void)
{
	errno = ENOSYS;
	return -1;
}

int getuinfo_r(void)
{
	errno = ENOSYS;
	return -1;
}

int getuinfox(void)
{
	errno = ENOSYS;
	return -1;
}
