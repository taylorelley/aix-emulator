/* M4 fact-gathering, Area 3: users and groups -- what getpwnam/getpwuid/
 * getgrgid return on real AIX vs under aixemu, and where the data lives.
 * Runs UNCHANGED on the AIX VM (IBM libc) and under aixemu with the open
 * libc; the two output streams are the comparison.
 *
 * Phases (bounded, deterministic):
 *  U1  identities: getuid/geteuid/getgid (kernel getuidx/getgidx) and
 *      getgroups (count + first entries).
 *  U2  getpwnam("root") / getpwuid(0): struct fields via the shared header
 *      AND a raw hexdump of the first 64 bytes (layout-independent truth:
 *      the open sysroot's struct passwd may not match AIX's, which has
 *      pw_change/pw_class between pw_gid and pw_gecos).
 *  U3  getgrgid(0): gr_name/gr_passwd/gr_gid/gr_mem[0..3] + hexdump.
 *  U4  negative lookups: getpwnam/getgrnam of a nonexistent name (NULL?).
 *  U5  the files: first lines of /etc/passwd and /etc/group as the probe
 *      sees them (password field masked) -- tells us whether the lookups
 *      agree with the file (file-backed) or not (methods/SEC-backed), and
 *      under aixemu shows the HOST file the open libc reads.
 *
 * Interface facts: getuidx/getgidx kernel calls (docs/abi/aixemu.md:
 * ID_EFFECTIVE 1, ID_REAL 2); getgroups is a kernel call (fs.c). struct
 * passwd/group layouts as declared by the shared open sysroot headers.
 *
 * Build and run (host):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/kusers.c -o /tmp/kusers
 *   (no kernel imports needed: everything is public libc API)
 * VM:     /tmp/kusers                       (via vm/remote.sh)
 * aixemu: AIXEMU_LIB=build/libc aixemu/aixemu /tmp/kusers
 * Expected: "kusers: done" and exit 0 (observation probe). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <pwd.h>
#include <grp.h>

static void hexdump(const void *p, size_t n)
{
	const unsigned char *b = p;
	for (size_t i = 0; i < n; i += 8) {
		printf("OBS   +%3zu: ", i);
		for (size_t j = 0; j < 8 && i + j < n; j++)
			printf("%02x ", b[i + j]);
		/* pointer-ish interpretation of each 8-byte word */
		for (size_t j = 0; j < 8 && i + j + 8 <= n; j += 8) {
			unsigned long w;
			memcpy(&w, b + i + j, 8);
			printf(" | %016lx", w);
		}
		printf("\n");
	}
}

static void show_passwd(const char *label, struct passwd *p)
{
	if (!p) {
		printf("OBS %s: NULL (errno=%d)\n", label, errno);
		return;
	}
	printf("OBS %s: name=[%s] passwd=[%s] uid=%d gid=%d\n", label,
	       p->pw_name ? p->pw_name : "(null)", p->pw_passwd ? p->pw_passwd : "(null)",
	       p->pw_uid, p->pw_gid);
	printf("OBS %s: gecos=[%s] dir=[%s] shell=[%s]\n", label,
	       p->pw_gecos ? p->pw_gecos : "(null)", p->pw_dir ? p->pw_dir : "(null)",
	       p->pw_shell ? p->pw_shell : "(null)");
	printf("OBS %s: raw struct (64 bytes):\n", label);
	hexdump(p, 64);
	/* layout-independent: what string does each 8-byte pointer slot hold? */
	{
		const unsigned long *w = (const unsigned long *)p;
		for (int i = 0; i < 8; i++) {
			if (!w[i]) {
				printf("OBS %s: slot +%d: NULL\n", label, 8 * i);
				continue;
			}
			char s[24];
			const char *sp = (const char *)w[i];
			int n = 0;
			for (; n < 20 && sp[n]; n++)
				s[n] = sp[n];
			s[n] = 0;
			printf("OBS %s: slot +%d: [%s]\n", label, 8 * i, s);
		}
	}
}

static void show_group(const char *label, struct group *g)
{
	if (!g) {
		printf("OBS %s: NULL (errno=%d)\n", label, errno);
		return;
	}
	printf("OBS %s: name=[%s] passwd=[%s] gid=%d\n", label,
	       g->gr_name ? g->gr_name : "(null)", g->gr_passwd ? g->gr_passwd : "(null)",
	       g->gr_gid);
	for (int i = 0; i < 4 && g->gr_mem && g->gr_mem[i]; i++)
		printf("OBS %s: gr_mem[%d]=[%s]\n", label, i, g->gr_mem[i]);
	printf("OBS %s: raw struct (32 bytes):\n", label);
	hexdump(g, 32);
}

/* Print the first `max` lines of a file, masking the password field. */
static void show_file(const char *path, int max)
{
	FILE *f = fopen(path, "r");
	if (!f) {
		printf("OBS U5 %s: fopen failed errno=%d (%s)\n", path, errno, strerror(errno));
		return;
	}
	char line[512];
	int n = 0;
	while (n < max && fgets(line, sizeof line, f)) {
		size_t len = strlen(line);
		while (len && (line[len - 1] == '\n' || line[len - 1] == '\r'))
			line[--len] = 0;
		/* mask field 1 (the password placeholder): name:****:rest */
		char *f1 = strchr(line, ':');
		if (f1) {
			*f1 = 0;
			char *f2 = strchr(f1 + 1, ':');
			if (f2) {
				*f2 = 0;
				printf("OBS U5 %s line %d: [%s]:****:%s\n", path, n + 1, line, f2 + 1);
			} else
				printf("OBS U5 %s line %d: [%s]:****\n", path, n + 1, line);
		} else
			printf("OBS U5 %s line %d: %s\n", path, n + 1, line);
		n++;
	}
	fclose(f);
}

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);
	printf("kusers: M4 area-3 probe (pid %ld)\n", (long)getpid());

	/* U1: identities */
	errno = 0;
	printf("OBS U1 getuid=%d geteuid=%d getgid=%d errno=%d\n",
	       getuid(), geteuid(), getgid(), errno);
	{
		int n = getgroups(0, 0);
		printf("OBS U1 getgroups(0,0)=%d errno=%d\n", n, errno);
		if (n > 0 && n < 64) {
			static gid_t list[64];
			n = getgroups(n, list);
			printf("OBS U1 groups:");
			for (int i = 0; i < n; i++)
				printf(" %d", list[i]);
			printf("\n");
		}
	}

	/* U2: passwd lookups */
	errno = 0;
	show_passwd("U2 getpwnam(root)", getpwnam("root"));
	errno = 0;
	show_passwd("U2 getpwuid(0)", getpwuid(0));

	/* U3: group lookups */
	errno = 0;
	show_group("U3 getgrgid(0)", getgrgid(0));

	/* U4: negative lookups */
	errno = 0;
	{
		struct passwd *p = getpwnam("nosuchuser_x9");
		printf("OBS U4 getpwnam(nosuchuser_x9)=%s errno=%d\n", p ? "non-NULL" : "NULL", errno);
	}
	errno = 0;
	{
		struct group *g = getgrnam("nosuchgrp_x9");
		printf("OBS U4 getgrnam(nosuchgrp_x9)=%s errno=%d\n", g ? "non-NULL" : "NULL", errno);
	}

	/* U5: the backing files as the probe sees them */
	show_file("/etc/passwd", 4);
	show_file("/etc/group", 4);

	printf("kusers: done\n");
	return 0;
}
