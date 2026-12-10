/* aixlibc: the wave-4 singleton stubs (missing-exports plan, Task 5 /
 * wave 4, step 2).
 *
 * The function stubs and the quotagroup data export are the internals
 * the plan routes here: the cron family (kleenup, clrlock, ttylock,
 * ttylocked — usr/sbin/cron imports them, usage analysis §2
 * #57/#66/#76/#77), wlmd's naccept/setpri (#69/#75), chfs64's
 * getvfsbyname/getvfsbytype/fshlpr_perror/invalid_reference/quotagroup
 * (#59/#61/#62/#64/#72), crontab's putpfileattr (#71), and gettimer
 * (Task 6 / controller ruling — it was unassigned in wave 4; kdb_64
 * and liblvm.a members import it, §2 #60).
 *
 * Signatures: naccept per <net/proto_uipc.h> (int, caddr_t, int * —
 * the accept shape), setpri per <sys/pri.h> (pid_t, int),
 * getvfsbyname/getvfsbytype per <sys/vfs.h> (struct vfs_ent *),
 * quotagroup per <sys/fs/quota_common.h> (extern char *quotagroup).
 * kleenup, clrlock, ttylock, ttylocked, fshlpr_perror, invalid_reference,
 * putpfileattr and gettimer carry guess-free `void' forms / assumed
 * signatures: kleenup/clrlock/ttylock/ttylocked/fshlpr_perror/
 * invalid_reference are declared in no header (cron/JFS2-internal
 * imports; <sys/corralid.h> only mentions kleenup(0,0,0) in a
 * comment). putpfileattr: <usersec.h> (private reference) declares it
 * in the unprototyped K&R form (`extern int putpfileattr();` under
 * _NO_PROTO); the !_NO_PROTO section suggests (char *, char *, void *,
 * int), but that reading is unverified (the header is not in the build
 * sysroot) — the stub ignores every argument either way. gettimer:
 * <sys/timers.h> maps gettimer(a,b) to the unprototyped
 * getinterval(a,b) — argument types unrecorded. The stubs ignore
 * whatever the caller passes (PPC64 argument registers).
 *
 * Behaviour *(assumed)* — all undocumented on this host; TODO #4
 * allows ENOSYS or empty results:
 * - The functions return -1 with errno ENOSYS (the wave-1 _B1_load
 *   convention); fshlpr_perror prints nothing (its message is the
 *   caller's business); invalid_reference changes nothing.
 * - The pointer-returning getvfs* pair return NULL with errno ENOSYS
 *   — the empty-results reading ("no such filesystem"), which is also
 *   the natural failure chfs64 handles.
 * - setpri: AIX wraps the setpri system call; this libc has no such
 *   syscall binding, so the stub reports the gap.
 * - quotagroup is NOT a stub: measured in IBM's libc (vm-ref
 *   shr_64.o) as a char* data export pointing at "system" (the
 *   default quota group — quota_common.h's "default names of the
 *   quotas files" family: qfname points at "quota", quotagroup at
 *   "system"). We export the same value; the RW class matches AIX's
 *   export list.
 */
#include <errno.h>
#include <sys/types.h>

/* <sys/vfs.h> is not carried by the sysroot; the struct is opaque
 * here and NULL is the only result the stubs can return. */
struct vfs_ent;

/* Hand-declared per the AIX 7.2 private headers (see header).
 * naccept's caddr_t is char * (the staged sys/types.h carries it only
 * under _GNU_SOURCE/_BSD_SOURCE; char * is the same type). */
int kleenup(void);
int putpfileattr(void);
struct vfs_ent *getvfsbyname(char *);
struct vfs_ent *getvfsbytype(int);
int fshlpr_perror(void);
int invalid_reference(void);
extern char *quotagroup;
int naccept(int, char *, int *);
int setpri(pid_t, int);
int clrlock(void);
int ttylock(void);
int ttylocked(void);
int gettimer(void);

int kleenup(void)
{
	errno = ENOSYS;
	return -1;
}

int putpfileattr(void)
{
	errno = ENOSYS;
	return -1;
}

struct vfs_ent *getvfsbyname(char *name)
{
	(void)name;
	errno = ENOSYS;
	return 0;
}

struct vfs_ent *getvfsbytype(int type)
{
	(void)type;
	errno = ENOSYS;
	return 0;
}

int fshlpr_perror(void)
{
	errno = ENOSYS;
	return -1;
}

int invalid_reference(void)
{
	errno = ENOSYS;
	return -1;
}

/* The measured IBM value (header): the default quota group name. */
char *quotagroup = "system";

int naccept(int fd, char *addr, int *addrlen)
{
	(void)fd;
	(void)addr;
	(void)addrlen;
	errno = ENOSYS;
	return -1;
}

int setpri(pid_t pid, int new_pri)
{
	(void)pid;
	(void)new_pri;
	errno = ENOSYS;
	return -1;
}

int clrlock(void)
{
	errno = ENOSYS;
	return -1;
}

int ttylock(void)
{
	errno = ENOSYS;
	return -1;
}

int ttylocked(void)
{
	errno = ENOSYS;
	return -1;
}

/* gettimer: kdb_64 + liblvm.a members (the Task-6 ruling); the
 * sys/timers.h macro evidence is in the header. */
int gettimer(void)
{
	errno = ENOSYS;
	return -1;
}
