/* m3wave3: wave 3 exports — regcmp/regex (V7), aclx*, security stubs,
 * __loadx (missing-exports plan, Task 4).
 *
 * Purpose: the four families of wave 3 — the V7-style regex pair
 * (imported by csum, and by libdbx.a/libinstall.a members), the aclx*
 * ACL quartet (imported by crontab), the security/user-db stubs
 * (GetUserAttrsUID/MatchAnyAuthsList imported by cron; getauthdb/
 * setauthdb imported by a libefssys member), and the loader internal
 * __loadx (usage analysis §3.2 item 7; no measured importer — the
 * family-mate load/loadbind belong to M2's loader work, not here).
 *
 * Contracts (all hand-declared: the open sysroot headers do not carry
 * any of these names — libgen.h in the built sysroot gates regcmp/
 * regex behind _XOPEN_SOURCE < 600, which this build does not use):
 * - libgen.h (AIX 7.2, private reference): char *regcmp(const char *,
 *   ...) and char *regex(const char *, const char *, ...). The V7
 *   pair: regcmp compiles a pattern, regex matches it.
 * - acl.h (AIX 7.2, private reference): aclx_get/aclx_put/
 *   aclx_gettypes/aclx_convert with the acl_type_t/acl_types_list_t
 *   types. This libc has no kernel ACL interface (__statxacl/
 *   __chxacl/__aclxcntl), so the implementations are ENOSYS stubs
 *   (TODO #4); the probe pins that convention.
 * - usersec.h (AIX 7.2, private reference): MatchAnyAuthsList(char *,
 *   char *), getauthdb(authdb_t), setauthdb(authdb_t, authdb_t) with
 *   authdb_t = char[16]; GetUserAttrsUID is declared in no header at
 *   all (cron-internal import). ENOSYS stubs per TODO #4.
 * - __loadx: declared in no header (loader internal; AIX export class
 *   SV). ENOSYS stub with an M2 merge note; the probe pins that.
 *
 * The regcmp/regex mapping pinned here (documented *(assumed)* in
 * libc/src/aix/regex7.c): musl's POSIX ERE behind the V7 surface —
 * \( \) are the only groups, * . [...] ^ $ pass through, + ? { } |
 * and bare ( ) are V7 literals (escaped for ERE), \ escapes keep
 * their meaning; regex returns a pointer into the subject string at
 * the match, NULL for no match; regcmp returns NULL for an invalid
 * pattern. V7 substitution varargs and group-output varargs are
 * accepted and ignored (no crash); the probe pins the two-argument
 * forms.
 *
 * Build and run (link the archive directly, as for the m3wave1 probe):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/m3wave3.c \
 *       -o /tmp/m3wave3 build/libc/libc.a
 *   AIXEMU_LIB=build/libc timeout 30 aixemu/aixemu /tmp/m3wave3
 * RED before the wave-3 files: the -nostdlib link fails — the sysroot's
 * link-only stub libc.a masks the gap under the default link, so add
 * -nostdlib:
 *   build/aixkit/bin/aix-cc -O1 -nostdlib tests/aixemu/progs/m3wave3.c \
 *       build/sysroot/usr/lib/crt0_64.o build/libc/libc.a \
 *       build/sysroot/usr/lib/libgcc.a -o /tmp/m3wave3
 *   -> undefined reference to `.regcmp', `.regex', `.aclx_get', ...
 * and the stub-linked binary fails to load under AIXEMU_LIB=build/libc:
 *   "regcmp not exported by libc.a(shr_64.o)" (and the other 10).
 */
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>

/* Hand-declared per AIX 7.2 <libgen.h> (private reference; see header). */
char *regcmp(const char *, ...);
char *regex(const char *, const char *, ...);

/* Hand-declared per AIX 7.2 <acl.h> (private reference; the built
 * sysroot carries no acl.h). */
#define MAX_ACL_TYPE_LEN 8
#define MAX_ACL_TYPES 16
typedef union _acl_type_t {
	char acl_type[MAX_ACL_TYPE_LEN];
	uint64_t u64;
} acl_type_t;
typedef struct _acl_types_list_t {
	uint32_t num_entries;
	uint32_t pad;
	acl_type_t entries[MAX_ACL_TYPES];
} acl_types_list_t;
int aclx_get(char *, uint64_t, acl_type_t *, void *, size_t *, mode_t *);
int aclx_put(char *, uint64_t, acl_type_t, void *, size_t, mode_t);
int aclx_gettypes(char *, acl_types_list_t *, size_t *);
int aclx_convert(void *, size_t, acl_type_t, void *, size_t *, acl_type_t,
    char *);

/* Hand-declared per AIX 7.2 <usersec.h> (private reference). */
typedef char authdb_t[16];
int MatchAnyAuthsList(char *, char *);
int getauthdb(authdb_t);
int setauthdb(authdb_t, authdb_t);
/* Declared in no header (cron-internal import; signature *(assumed)*). */
int GetUserAttrsUID(void);

/* Loader internal; declared in no header (AIX export class SV). */
int __loadx(void);

static int fails;
static void chk(int ok, const char *what)
{
	if (!ok) {
		printf("FAIL %s\n", what);
		fails++;
	}
}

/* An ENOSYS stub: -1 with errno ENOSYS (the wave-1 _B1_load convention). */
static void chk_enosys(int rc, const char *what)
{
	chk(rc == -1 && errno == ENOSYS, what);
}

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);

	/* ---- regcmp/regex: the V7-over-ERE mapping ---- */
	char *p = regcmp("abc");
	chk(p != 0, "regcmp compiles a literal");
	chk(p && !strcmp(regex(p, "xyzabc"), "abc"), "literal match returns the match point");
	chk(p && regex(p, "abd") == 0, "literal miss is NULL");

	p = regcmp("a.c");
	chk(p && regex(p, "abc") != 0, "dot matches any character");
	chk(p && regex(p, "ac") == 0, "dot needs its character");

	p = regcmp("a[b-d]c");
	chk(p && regex(p, "abc") != 0, "character class matches");
	chk(p && regex(p, "aec") == 0, "character class excludes");

	p = regcmp("^abc$");
	chk(p && regex(p, "abc") != 0, "anchors match the whole string");
	chk(p && regex(p, "xabcy") == 0, "^...$ is not a substring search");
	chk(p && regex(p, "abcx") == 0, "$ anchors the string end");

	p = regcmp("a\\(bc\\)d");
	chk(p && regex(p, "abcd") != 0, "\\( \\) group contents are required");
	chk(p && regex(p, "abd") == 0, "group contents are not optional");

	p = regcmp("a\\*b");
	chk(p && regex(p, "a*b") != 0, "\\* is a literal star");
	chk(p && regex(p, "axb") == 0, "\\* does not become a quantifier");
	p = regcmp("a*b");
	chk(p && regex(p, "aaab") != 0, "bare * is a quantifier");
	const char *star = "a*b";
	chk(p && regex(p, star) == star + 2,
	    "bare * quantifies 'a' (the match starts at the 'b', not the star)");

	p = regcmp("a+b");
	chk(p && regex(p, "a+b") != 0, "+ is a V7 literal");
	chk(p && regex(p, "ab") == 0, "+ does not become a quantifier");

	chk(regcmp("*") == 0, "regcmp rejects a dangling quantifier");

	/* ---- aclx*: ENOSYS stubs (no kernel ACL interface in this libc) ---- */
	acl_type_t type;
	char buf[64];
	size_t sz = sizeof buf;
	mode_t mode;
	errno = 0;
	chk_enosys(aclx_get("/nonexistent", 0, &type, buf, &sz, &mode),
	    "aclx_get ENOSYS");
	errno = 0;
	chk_enosys(aclx_put("/nonexistent", 0x02, type, buf, 0, 0),
	    "aclx_put ENOSYS");
	acl_types_list_t types;
	errno = 0;
	chk_enosys(aclx_gettypes("/nonexistent", &types, &sz),
	    "aclx_gettypes ENOSYS");
	errno = 0;
	chk_enosys(aclx_convert(buf, 0, type, buf, &sz, type, 0),
	    "aclx_convert ENOSYS");

	/* ---- security stubs: ENOSYS (TODO #4) ---- */
	errno = 0;
	chk_enosys(MatchAnyAuthsList("root", "root.system"),
	    "MatchAnyAuthsList ENOSYS");
	authdb_t db;
	errno = 0;
	chk_enosys(getauthdb(db), "getauthdb ENOSYS");
	errno = 0;
	chk_enosys(setauthdb(db, db), "setauthdb ENOSYS");
	errno = 0;
	chk_enosys(GetUserAttrsUID(), "GetUserAttrsUID ENOSYS");

	/* ---- __loadx: ENOSYS stub (M2 merge note) ---- */
	errno = 0;
	chk_enosys(__loadx(), "__loadx ENOSYS");

	if (fails) {
		printf("FAIL m3wave3 (%d)\n", fails);
		return 1;
	}
	printf("OK m3wave3\n");
	return 0;
}
