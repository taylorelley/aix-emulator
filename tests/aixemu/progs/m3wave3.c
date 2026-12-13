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
 * libc/src/aix/regex7.c): musl's POSIX ERE behind the regcmp surface —
 * regcmp concatenates its (char *)0-terminated arguments; * . [...]
 * ^ $ + {m,n} and ( ) are operators, (re)$n copies the group's text to
 * regex's (n+1)th argument after the subject, ? and | are literals, \c
 * is the literal c; regex returns a pointer just past the match and
 * sets __loc1 to its start, NULL for no match; regcmp returns NULL for
 * an invalid pattern, and its token is released with free().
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
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

/* Hand-declared per AIX 7.2 <libgen.h> (private reference; see header). */
char *regcmp(const char *, ...);
char *regex(const char *, const char *, ...);
extern char *__loc1;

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

	/* ---- regcmp/regex: the regcmp-over-ERE mapping ---- */
	const char *subj = "xyzabc!";
	char *p = regcmp("abc", (char *)0);
	chk(p != 0, "regcmp compiles a literal");
	chk(p && regex(p, subj) == subj + 6, "regex returns the character after the match");
	chk(p && __loc1 == subj + 3, "__loc1 is the match start");
	chk(p && regex(p, "abd") == 0, "literal miss is NULL");
	free(p);

	p = regcmp("^ab", "cd$", (char *)0);
	chk(p && regex(p, "abcd") != 0, "regcmp concatenates its arguments");
	chk(p && regex(p, "abXY") == 0, "every fragment is compiled");
	free(p);

	p = regcmp("a.c", (char *)0);
	chk(p && regex(p, "abc") != 0, "dot matches any character");
	chk(p && regex(p, "ac") == 0, "dot needs its character");

	p = regcmp("a[b-d]c", (char *)0);
	chk(p && regex(p, "abc") != 0, "character class matches");
	chk(p && regex(p, "aec") == 0, "character class excludes");

	p = regcmp("^[^]+]$", (char *)0);
	chk(p && regex(p, "\\") != 0, "] after [^ is a class member");
	chk(p && regex(p, "+") == 0, "the class excludes ] and +");
	chk(p && regex(p, "]") == 0, "the class excludes ]");

	p = regcmp("^abc$", (char *)0);
	chk(p && regex(p, "abc") != 0, "anchors match the whole string");
	chk(p && regex(p, "xabcy") == 0, "^...$ is not a substring search");
	chk(p && regex(p, "abcx") == 0, "$ anchors the string end");

	p = regcmp("a(bc)d", (char *)0);
	chk(p && regex(p, "abcd") != 0, "( ) group contents are required");
	chk(p && regex(p, "abd") == 0, "group contents are not optional");
	p = regcmp("a\\(b", (char *)0);
	chk(p && regex(p, "a(b") != 0, "\\( is a literal paren");

	p = regcmp("a\\*b", (char *)0);
	chk(p && regex(p, "a*b") != 0, "\\* is a literal star");
	chk(p && regex(p, "axb") == 0, "\\* does not become a quantifier");
	p = regcmp("a*b", (char *)0);
	chk(p && regex(p, "aaab") != 0, "bare * is a quantifier");
	const char *star = "a*b";
	chk(p && regex(p, star) == star + 3 && __loc1 == star + 2,
	    "bare * quantifies 'a' (the match starts at the 'b', not the star)");

	p = regcmp("^[0-9]+$", (char *)0);
	chk(p && regex(p, "123") != 0, "+ is one-or-more");
	chk(p && regex(p, "") == 0, "+ needs one");
	p = regcmp("^a{2,3}$", (char *)0);
	chk(p && regex(p, "aa") != 0 && regex(p, "aaa") != 0, "{m,n} repeats");
	chk(p && regex(p, "a") == 0 && regex(p, "aaaa") == 0, "{m,n} bounds");
	p = regcmp("a?b", (char *)0);
	chk(p && regex(p, "a?b") != 0 && regex(p, "b") == 0, "? is a literal");

	char out0[16] = "unset", out1[16] = "unset";
	p = regcmp("(abc)$0", (char *)0);
	chk(p && regex(p, "xabc", out0) != 0 && !strcmp(out0, "abc"),
	    "(re)$0 copies the group to the first output argument");
	p = regcmp("([a-z]+)$1:([0-9]+)$0", (char *)0);
	chk(p && regex(p, "key:42", out0, out1) != 0 &&
	    !strcmp(out0, "42") && !strcmp(out1, "key"),
	    "$n selects the (n+1)th output argument");

	chk(regcmp("*", (char *)0) == 0, "regcmp rejects a dangling quantifier");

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
