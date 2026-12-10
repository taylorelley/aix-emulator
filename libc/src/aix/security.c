/* aixlibc: the security/user-db stubs (missing-exports plan, Task 4 /
 * wave 3).
 *
 * Who imports the family (usage analysis §2 #44-45, §4): usr/sbin/cron
 * imports GetUserAttrsUID and MatchAnyAuthsList from libc.a(shr_64.o);
 * a libefssys.a member imports getauthdb/setauthdb. The open sysroot
 * headers carry no usersec.h; MatchAnyAuthsList/getauthdb/setauthdb
 * are hand-declared to AIX 7.2's <usersec.h> (private reference; names
 * and signatures are interface facts). GetUserAttrsUID is declared in
 * no header at all — a cron-internal import, signature unknown.
 *
 * These are the AIX security/user-attribute database interfaces
 * (authorisation lists, authentication databases). Their behaviour is
 * undocumented on this host and the user database they read does not
 * exist here; TODO #4 explicitly allows ENOSYS or empty results for
 * undocumented security/user-db behaviour. *(assumed)*: the error
 * convention is -1 with errno ENOSYS (the wave-1 _B1_load
 * convention); callers that treat the error as "no authorisations /
 * no database" get the empty-results reading of TODO #4 as well.
 * GetUserAttrsUID's parameter list is a guess-free `void' — the stub
 * ignores whatever the caller passes (PPC64 argument registers).
 */
#include <errno.h>

/* Hand-declared per AIX 7.2 <usersec.h> (private reference; see header). */
typedef char authdb_t[16];
int MatchAnyAuthsList(char *, char *);
int getauthdb(authdb_t);
int setauthdb(authdb_t, authdb_t);
/* Declared in no header (cron-internal import; signature *(assumed)*). */
int GetUserAttrsUID(void);

int MatchAnyAuthsList(char *user, char *list)
{
	(void)user;
	(void)list;
	errno = ENOSYS;
	return -1;
}

int getauthdb(authdb_t db)
{
	(void)db;
	errno = ENOSYS;
	return -1;
}

int setauthdb(authdb_t db1, authdb_t db2)
{
	(void)db1;
	(void)db2;
	errno = ENOSYS;
	return -1;
}

int GetUserAttrsUID(void)
{
	errno = ENOSYS;
	return -1;
}
