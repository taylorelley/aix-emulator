/* aixlibc: the users/groups database.
 *
 * AIX resolves users and groups inside libc -- getpwnam/getpwuid/getgrnam/
 * getgrgid are not kernel calls (nothing in libc/unix.imp). musl's versions
 * read /etc/passwd and /etc/group, which under aixemu are the HOST's Linux
 * files, so the guest would see root's home /root and shell /bin/bash, the
 * password placeholder "x" and gid 0 named "root"; and a lookup that finds
 * nothing leaves errno stale. AIX programs expect AIX data.
 *
 * So the database is built in (M4 ruling 4): a minimal table, no host files,
 * no methods emulation. build.sh leaves musl's passwd/getpw* and
 * passwd/getgr* sources out of the library for that reason, and this file is
 * the only provider of the names below.
 *
 * The values are the AIX 7.2 VM record (tests/aixemu/progs/kusers.c U2-U4):
 *
 *   getpwnam("root") == getpwuid(0):  name "root", passwd "", uid 0, gid 0,
 *                                     gecos "", dir "/", shell "/usr/bin/ksh"
 *   getgrgid(0):                      name "system", passwd "!", gid 0,
 *                                     gr_mem[0] "root"
 *   a name or id that is not in the table: NULL, errno 3
 *
 * The layouts are the open sysroot's struct passwd (7 fields: name, passwd,
 * uid, gid, gecos, dir, shell) and struct group (name, passwd, gid, gr_mem).
 * Reading the VM's record through those headers yields exactly these values
 * on AIX, so they are the interop contract -- not AIX's documented 9-field
 * struct passwd with pw_change/pw_class.
 *
 * Coverage (what a program realistically calls): getpwnam, getpwuid,
 * getpwnam_r, getpwuid_r, getgrnam, getgrgid, getgrnam_r, getgrgid_r, and
 * the getpwent/getgrent iterators with setpwent/endpwent and setgrent/
 * endgrent. Not provided here, unchanged from before: AIX's stream _r
 * variants (getpwent_r, setgrent_r, ...), the shadow names, and
 * getgrouplist/initgroups -- the supplementary-group list AIX gives root is
 * not derivable from the ruled data, so those stay musl's (and initgroups,
 * the only exported one of them, still walks /etc/group).
 */
#include <errno.h>
#include <grp.h>
#include <pwd.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* A lookup that finds nothing leaves errno=3 (VM record). AIX's own table
 * numbers ENOENT 2 and ESRCH 3, so the value is not ENOENT; 3 is the
 * contract, whatever its name in AIX's errno.h. */
#define NOENTRY 3

/* ---- the database ---- */

static struct passwd user_root = {
	.pw_name = "root",
	.pw_passwd = "",
	.pw_uid = 0,
	.pw_gid = 0,
	.pw_gecos = "",
	.pw_dir = "/",
	.pw_shell = "/usr/bin/ksh",
};

static char *group_system_mem[] = { "root", 0 };

static struct group group_system = {
	.gr_name = "system",
	.gr_passwd = "!",
	.gr_gid = 0,
	.gr_mem = group_system_mem,
};

/* Iteration order of the getpwent/getgrent family. */
static struct passwd *const users[] = { &user_root };
static struct group *const groups[] = { &group_system };

/* name given: match by name; name == 0: match by uid. One helper serves both
 * the name and the id lookup (and getpwnam_r/getpwuid_r), as musl's
 * __getpw_a did. */
static struct passwd *lookup_user(const char *name, uid_t uid)
{
	size_t i;

	for (i = 0; i < sizeof users / sizeof *users; i++)
		if (name ? !strcmp(name, users[i]->pw_name)
		         : users[i]->pw_uid == uid)
			return users[i];
	return 0;
}

static struct group *lookup_group(const char *name, gid_t gid)
{
	size_t i;

	for (i = 0; i < sizeof groups / sizeof *groups; i++)
		if (name ? !strcmp(name, groups[i]->gr_name)
		         : groups[i]->gr_gid == gid)
			return groups[i];
	return 0;
}

/* ---- the _r forms: strings and the gr_mem array go into the caller's buf ---- */

/* Copy s, nul included, at p; returns the position after it. */
static char *putstr(char *p, const char *s)
{
	size_t n = strlen(s) + 1;

	memcpy(p, s, n);
	return p + n;
}

/* Returns 0, or ERANGE when buf is too small for src's strings. */
static int fill_passwd(const struct passwd *src, char *buf, size_t size, struct passwd *pw)
{
	/* The five string fields, in the order they are laid out in buf: the
	 * struct's field order has the uid and gid between passwd and gecos. */
	const char *s[5];
	size_t len = 0;
	char *p;
	int i;

	s[0] = src->pw_name;
	s[1] = src->pw_passwd;
	s[2] = src->pw_gecos;
	s[3] = src->pw_dir;
	s[4] = src->pw_shell;
	for (i = 0; i < 5; i++)
		len += strlen(s[i]) + 1;
	if (size < len)
		return ERANGE;
	p = buf;
	pw->pw_name = p;
	p = putstr(p, s[0]);
	pw->pw_passwd = p;
	p = putstr(p, s[1]);
	pw->pw_uid = src->pw_uid;
	pw->pw_gid = src->pw_gid;
	pw->pw_gecos = p;
	p = putstr(p, s[2]);
	pw->pw_dir = p;
	p = putstr(p, s[3]);
	pw->pw_shell = p;
	p = putstr(p, s[4]);
	return 0;
}

/* The _r contract musl's have: 0 on success with *res set, ERANGE with *res
 * null when buf is too small, and 0 with *res null (errno NOENTRY) when the
 * lookup found nothing -- a caller that checks the return value and then
 * *res sees the same thing either way. */
static int store_passwd(const struct passwd *src, struct passwd *pw, char *buf, size_t size, struct passwd **res)
{
	int rv;

	*res = 0;
	if (!src) {
		errno = NOENTRY;
		return 0;
	}
	rv = fill_passwd(src, buf, size, pw);
	if (rv)
		errno = rv;
	else
		*res = pw;
	return rv;
}

static int fill_group(const struct group *src, char *buf, size_t size, struct group *gr)
{
	size_t nmem = 0, len = 0, off;
	char *p;
	size_t i;

	while (src->gr_mem[nmem])
		nmem++;
	off = (16 - ((uintptr_t)buf & 15)) & 15;
	for (i = 0; i < nmem; i++)
		len += strlen(src->gr_mem[i]) + 1;
	len += strlen(src->gr_name) + 1 + strlen(src->gr_passwd) + 1;
	if (size < off + (nmem + 1) * sizeof(char *) + len)
		return ERANGE;
	p = buf + off;
	gr->gr_mem = (char **)p;
	p += (nmem + 1) * sizeof(char *);
	gr->gr_name = p;
	p = putstr(p, src->gr_name);
	gr->gr_passwd = p;
	p = putstr(p, src->gr_passwd);
	gr->gr_gid = src->gr_gid;
	for (i = 0; i < nmem; i++) {
		gr->gr_mem[i] = p;
		p = putstr(p, src->gr_mem[i]);
	}
	gr->gr_mem[nmem] = 0;
	return 0;
}

static int store_group(const struct group *src, struct group *gr, char *buf, size_t size, struct group **res)
{
	int rv;

	*res = 0;
	if (!src) {
		errno = NOENTRY;
		return 0;
	}
	rv = fill_group(src, buf, size, gr);
	if (rv)
		errno = rv;
	else
		*res = gr;
	return rv;
}

/* ---- users ---- */

struct passwd *getpwnam(const char *name)
{
	struct passwd *u = lookup_user(name, 0);

	if (!u)
		errno = NOENTRY;
	return u;
}

struct passwd *getpwuid(uid_t uid)
{
	struct passwd *u = lookup_user(0, uid);

	if (!u)
		errno = NOENTRY;
	return u;
}

int getpwnam_r(const char *name, struct passwd *pw, char *buf, size_t size, struct passwd **res)
{
	return store_passwd(lookup_user(name, 0), pw, buf, size, res);
}

int getpwuid_r(uid_t uid, struct passwd *pw, char *buf, size_t size, struct passwd **res)
{
	return store_passwd(lookup_user(0, uid), pw, buf, size, res);
}

static size_t user_next;

struct passwd *getpwent(void)
{
	if (user_next >= sizeof users / sizeof *users)
		return 0;
	return users[user_next++];
}

/* Both rewind: with no file behind the table there is nothing to close, and
 * AIX's getpwent reopens after endpwent, so either leaves the first entry
 * next. */
void setpwent(void) { user_next = 0; }
void endpwent(void) { user_next = 0; }

/* ---- groups ---- */

struct group *getgrnam(const char *name)
{
	struct group *g = lookup_group(name, 0);

	if (!g)
		errno = NOENTRY;
	return g;
}

struct group *getgrgid(gid_t gid)
{
	struct group *g = lookup_group(0, gid);

	if (!g)
		errno = NOENTRY;
	return g;
}

int getgrnam_r(const char *name, struct group *gr, char *buf, size_t size, struct group **res)
{
	return store_group(lookup_group(name, 0), gr, buf, size, res);
}

int getgrgid_r(gid_t gid, struct group *gr, char *buf, size_t size, struct group **res)
{
	return store_group(lookup_group(0, gid), gr, buf, size, res);
}

static size_t group_next;

struct group *getgrent(void)
{
	if (group_next >= sizeof groups / sizeof *groups)
		return 0;
	return groups[group_next++];
}

void setgrent(void) { group_next = 0; }
void endgrent(void) { group_next = 0; }