/* M4 area 3 (users and groups): the AIX record, as assertions.
 *
 * The values checked here are the AIX 7.2 VM record (the fact report's
 * Area 3; the raw slot dump is /tmp/opencode/vm-kusers.out). Under aixemu
 * they must come from the libc's own database, never from the host's
 * /etc/passwd and /etc/group -- an AIX program that sees root's home /root,
 * shell /bin/bash or gid 0 named "root" is looking at Linux data.
 *
 * Phases (bounded, deterministic):
 *  U0  the layouts the contract rests on: the open sysroot's 7-field struct
 *      passwd and 4-field struct group (the VM's record reads correctly
 *      through them on AIX).
 *  U1  identities -- printed, not asserted: getuid/geteuid/getgid and the
 *      supplementary group count are kernel answers, and the count is the
 *      host's, not this database's.
 *  U2  getpwnam("root") and getpwuid(0): every field of the record.
 *  U3  getgrgid(0): name, passwd, gid, gr_mem.
 *  U4  negative lookups: NULL and errno=3, the value AIX's lookups leave for
 *      a name or id that is not in the database (AIX numbers ENOENT 2).
 *  U5  the getpwent/getgrent iterators: first entry, end, and rewind.
 *  U6  no host leakage: the record must not be the one the host's
 *      /etc/passwd holds. The exact-value checks above are what prove the
 *      data is AIX's; this compares the record against the file as the
 *      probe reads it, and reports "skip" when the two happen to agree (a
 *      host whose file already holds the AIX values cannot be told apart),
 *      so this phase never fails on its own.
 *
 * Build and run (host):
 *   build/aixkit/bin/aix-cc -O1 -Wall tests/aixemu/progs/kusers.c -o /tmp/kusers
 *   AIXEMU_LIB=build/libc aixemu/aixemu /tmp/kusers      (exit 0 = all pass)
 *
 * Anti-leak gate -- a libc that reads the files fails this, one that does
 * not passes it (AIXEMU_ROOT overlays absolute paths, aixemu/fs.c xpath()):
 *   mkdir -p /tmp/poison/etc
 *   printf 'root:POISON:0:0:POISON:/poison:/bin/sh\n' > /tmp/poison/etc/passwd
 *   printf 'poison:POISON:0:root\n'                   > /tmp/poison/etc/group
 *   AIXEMU_ROOT=/tmp/poison AIXEMU_LIB=build/libc aixemu/aixemu /tmp/kusers
 */
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <pwd.h>
#include <grp.h>

static int fails;

static void ck(const char *what, const char *got, const char *want)
{
	if (!got) {
		printf("FAIL %s: (null), want [%s]\n", what, want);
		fails++;
	} else if (strcmp(got, want)) {
		printf("FAIL %s: [%s], want [%s]\n", what, got, want);
		fails++;
	} else
		printf("ok   %s = [%s]\n", what, got);
}

static void ckn(const char *what, long got, long want)
{
	if (got != want) {
		printf("FAIL %s: %ld, want %ld\n", what, got, want);
		fails++;
	} else
		printf("ok   %s = %ld\n", what, got);
}

static void ckk(const char *what, int ok, const char *detail)
{
	if (!ok) {
		printf("FAIL %s: %s\n", what, detail);
		fails++;
	} else
		printf("ok   %s\n", what);
}

/* The root record, as the VM reported it. `label` names the lookup. */
static void check_passwd(const char *label, struct passwd *p)
{
	char what[64];

	if (!p) {
		printf("FAIL %s: NULL (errno=%d)\n", label, errno);
		fails++;
		return;
	}
	snprintf(what, sizeof what, "%s name", label);
	ck(what, p->pw_name, "root");
	snprintf(what, sizeof what, "%s passwd", label);
	ck(what, p->pw_passwd, "");
	snprintf(what, sizeof what, "%s uid", label);
	ckn(what, (long)p->pw_uid, 0);
	snprintf(what, sizeof what, "%s gid", label);
	ckn(what, (long)p->pw_gid, 0);
	snprintf(what, sizeof what, "%s gecos", label);
	ck(what, p->pw_gecos, "");
	snprintf(what, sizeof what, "%s dir", label);
	ck(what, p->pw_dir, "/");
	snprintf(what, sizeof what, "%s shell", label);
	ck(what, p->pw_shell, "/usr/bin/ksh");
}

/* The first line of `path`, split into at most 7 colon-separated fields
 * (name, passwd, uid, gid, gecos, dir, shell). Returns 0 when the file
 * cannot be read or has no first line. */
static int read_line_fields(const char *path, char out[7][64], int *nf)
{
	FILE *f = fopen(path, "r");
	char line[512];
	int i = 0;
	char *p, *c;

	*nf = 0;
	if (!f)
		return 0;
	if (!fgets(line, sizeof line, f)) {
		fclose(f);
		return 0;
	}
	fclose(f);
	{
		size_t m = strlen(line);

		while (m && (line[m - 1] == '\n' || line[m - 1] == '\r'))
			line[--m] = 0;
	}
	for (p = line; i < 7 && (c = strchr(p, ':')) != 0; i++, p = c + 1) {
		size_t n = (size_t)(c - p) < 63 ? (size_t)(c - p) : 63;

		memcpy(out[i], p, n);
		out[i][n] = 0;
	}
	if (i < 7) {
		size_t n = strlen(p) < 63 ? strlen(p) : 63;

		memcpy(out[i], p, n);
		out[i][n] = 0;
		i++;
	}
	*nf = i;
	return 1;
}

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);
	printf("kusers: M4 area-3 assertions (pid %ld)\n", (long)getpid());

	/* U0: the layouts the contract rests on */
	ckn("U0 sizeof(struct passwd)", (long)sizeof(struct passwd), 48);
	ckn("U0 sizeof(struct group)", (long)sizeof(struct group), 32);

	/* U1: identities (informational) */
	printf("OBS U1 getuid=%d geteuid=%d getgid=%d getgroups(0,0)=%d\n",
	       getuid(), geteuid(), getgid(), getgroups(0, 0));

	/* U2: passwd lookups */
	errno = 0;
	check_passwd("U2 getpwnam(root)", getpwnam("root"));
	errno = 0;
	check_passwd("U2 getpwuid(0)", getpwuid(0));

	/* The _r form must land the same record in the caller's buffer. */
	{
		static char buf[256];
		struct passwd pw;
		struct passwd *res = 0;

		errno = 0;
		ckn("U2 getpwnam_r", (long)getpwnam_r("root", &pw, buf, sizeof buf, &res), 0);
		if (res) {
			ck("U2 getpwnam_r name", res->pw_name, "root");
			ck("U2 getpwnam_r passwd", res->pw_passwd, "");
			ck("U2 getpwnam_r dir", res->pw_dir, "/");
			ck("U2 getpwnam_r shell", res->pw_shell, "/usr/bin/ksh");
		} else {
			printf("FAIL U2 getpwnam_r: result null (errno=%d)\n", errno);
			fails++;
		}
	}

	/* U3: group lookup */
	errno = 0;
	{
		struct group *g = getgrgid(0);

		if (!g) {
			printf("FAIL U3 getgrgid(0): NULL (errno=%d)\n", errno);
			fails++;
		} else {
			ck("U3 name", g->gr_name, "system");
			ck("U3 passwd", g->gr_passwd, "!");
			ckn("U3 gid", (long)g->gr_gid, 0);
			ck("U3 gr_mem[0]", g->gr_mem ? g->gr_mem[0] : 0, "root");
			ckk("U3 gr_mem ends", !g->gr_mem || !g->gr_mem[1], "has a second member");
		}
	}
	{
		static char buf[256];
		struct group gr;
		struct group *res = 0;

		errno = 0;
		ckn("U3 getgrgid_r", (long)getgrgid_r(0, &gr, buf, sizeof buf, &res), 0);
		if (res) {
			ck("U3 getgrgid_r name", res->gr_name, "system");
			ck("U3 getgrgid_r gr_mem[0]", res->gr_mem ? res->gr_mem[0] : 0, "root");
		} else {
			printf("FAIL U3 getgrgid_r: result null (errno=%d)\n", errno);
			fails++;
		}
	}

	/* U4: negative lookups -- NULL and errno=3, not a stale errno */
	errno = 12345;
	ckk("U4 getpwnam(missing)", getpwnam("nosuchuser_x9") == 0, "not null");
	ckn("U4 getpwnam errno", errno, 3);
	errno = 12345;
	ckk("U4 getpwuid(missing)", getpwuid((uid_t)99999) == 0, "not null");
	ckn("U4 getpwuid errno", errno, 3);
	errno = 12345;
	ckk("U4 getgrnam(missing)", getgrnam("nosuchgrp_x9") == 0, "not null");
	ckn("U4 getgrnam errno", errno, 3);
	errno = 12345;
	ckk("U4 getgrgid(missing)", getgrgid((gid_t)99999) == 0, "not null");
	ckn("U4 getgrgid errno", errno, 3);

	/* U5: the iterators */
	{
		struct passwd *p;

		setpwent();
		p = getpwent();
		ckk("U5 getpwent first entry", p && !strcmp(p->pw_name, "root"), "not root");
		ckk("U5 getpwent past the end", getpwent() == 0, "returned another entry");
		ckk("U5 getpwent stays at the end", getpwent() == 0, "returned an entry");
		setpwent();
		p = getpwent();
		ckk("U5 setpwent rewinds", p && !strcmp(p->pw_name, "root"), "not root");
		endpwent();
		p = getpwent();
		ckk("U5 endpwent rewinds", p && !strcmp(p->pw_name, "root"), "not root");
	}
	{
		struct group *g;

		setgrent();
		g = getgrent();
		ckk("U5 getgrent first entry", g && !strcmp(g->gr_name, "system"), "not system");
		ckk("U5 getgrent past the end", getgrent() == 0, "returned another entry");
		setgrent();
		g = getgrent();
		ckk("U5 setgrent rewinds", g && !strcmp(g->gr_name, "system"), "not system");
		endgrent();
		g = getgrent();
		ckk("U5 endgrent rewinds", g && !strcmp(g->gr_name, "system"), "not system");
	}

	/* U6: the record must not be the host file's */
	{
		char f[7][64];
		int nf = 0;
		struct passwd *p = getpwnam("root");

		if (p && read_line_fields("/etc/passwd", f, &nf) && nf >= 7) {
			if (!strcmp(f[5], p->pw_dir) && !strcmp(f[6], p->pw_shell)
			 && !strcmp(f[1], p->pw_passwd))
				printf("skip U6 host file holds the same record; cannot tell\n");
			else
				printf("ok   U6 record is not the host /etc/passwd one (%s:%s:%s vs %s:%s:%s)\n",
				       f[1], f[5], f[6], p->pw_passwd, p->pw_dir, p->pw_shell);
		} else
			printf("skip U6 /etc/passwd unreadable here\n");
	}

	if (fails)
		printf("kusers: FAIL (%d)\n", fails);
	else
		printf("kusers: PASS\n");
	return fails ? 1 : 0;
}