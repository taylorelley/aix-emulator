/* aixlibc: regcmp/regex — AIX's V7-style regular-expression pair
 * (missing-exports plan, Task 4 / wave 3).
 *
 * Who imports the pair (usage analysis §2 #73-74): usr/bin/csum
 * imports both from libc.a(shr_64.o) (measured on csum's loader
 * section: both are TOC entries; four call sites for regcmp, three
 * for regex), and libdbx.a/libinstall.a members import them too.
 * The built sysroot's <libgen.h> gates the declarations behind
 * _XOPEN_SOURCE < 600 (this build uses 700), so the prototypes below
 * are hand-declared to AIX 7.2's <libgen.h> signatures (private
 * reference; names and signatures are interface facts):
 *   char *regcmp(const char *, ...);
 *   char *regex(const char *, const char *, ...);
 *
 * IBM's implementation (read from the disassembly of
 * private/vm-ref/libc.a(shr_64.o) — interface facts only, recorded
 * here): regcmp is variadic; it walks a NULL-terminated list of
 * string arguments (the pattern first, then V7 substitution strings),
 * mallocs 2*(sum of their lengths)+5 for the compiled program, and
 * returns it. regex is variadic too; it saves the argument registers,
 * runs the match through an internal engine with a setjmp error path,
 * and copies matched group text for the varargs area. V7's group
 * output mechanism is therefore real on AIX; its exact calling form
 * is not reconstructable from here.
 *
 * This implementation: musl's POSIX ERE engine (regcomp/regexec, the
 * AIX-layout regex_t this libc's headers stage — the TNFA rides in
 * re_comp via musl's TRE_REGEX_T_FIELD) behind the V7 surface.
 *
 * *(assumed)* — the mapping below is ours, documented and pinned by
 * tests/aixemu/progs/m3wave3.c; AIX's exact V7 behaviour is unrecorded
 * on this host:
 * - Pattern translation (V7 -> POSIX ERE), the only syntactic surface
 *   where the two APIs differ:
 *   \( \)  are the groups (translated to ERE ( ));
 *   * . [..] [^..] ^ $ pass through (same syntax and meaning; musl
 *     without REG_NEWLINE anchors ^ $ to the string, as V7 does);
 *   + ? { } | and bare ( ) are V7 literals — escaped so ERE keeps
 *     them literal (V7 has no repetition/alternation beyond *);
 *   \ escapes: \( \) become groups, every other \c keeps the
 *     backslash (ERE reads \c as the literal c for ordinary c, and as
 *     a literal for metacharacters — matching V7's "backslash makes
 *     it plain"); a trailing backslash passes through and regcomp
 *     rejects the pattern (regcmp returns NULL).
 *   Inside [...], characters copy through; \ consumes the next
 *     character too; ] closes the class except as its first
 *     character (the V7/POSIX first-] rule). In-class escapes beyond
 *     this are unverified.
 * - regcmp compiles with REG_EXTENDED into a calloc'd regex_t and
 *   returns it as the V7 prog token; NULL for an invalid pattern
 *   (errno untouched — V7 sets none). The prog is never freed: V7 has
 *   no free API and IBM's regcmp mallocs its program too (measured
 *   above), so a leaked compiled pattern is the V7 way.
 * - Varargs: regcmp's V7 substitution strings and regex's group
 *   output pointers are accepted and ignored. Writing to regex's
 *   varargs would risk faulting callers that pass non-pointer values
 *   (csum's call sites pass computed values in the third register);
 *   ignoring them is the safe mapping, and the two-argument forms are
 *   what the probe pins. Groups compile (after translation) but are
 *   not reported.
 * - regex returns a pointer into the subject string at the match
 *   (the V7 convention), or NULL for no match; a regexec error also
 *   maps to NULL (V7's failure surface is just NULL).
 */
#include <errno.h>
#include <regex.h>
#include <stdlib.h>
#include <string.h>

/* Hand-declared per AIX 7.2 <libgen.h> (private reference; see header). */
char *regcmp(const char *, ...);
char *regex(const char *, const char *, ...);

/* Translate a V7 pattern to POSIX ERE (the mapping in the header).
 * Returns a malloc'd string, or NULL on allocation failure. */
static char *v7_to_ere(const char *pat)
{
	size_t n = strlen(pat);
	char *out = malloc(2 * n + 1);
	if (!out)
		return 0;
	char *w = out;
	int in_class = 0, class_first = 0;
	for (const char *p = pat; *p; p++) {
		char c = *p;
		if (in_class) {
			*w++ = c;
			if (c == '\\' && p[1])
				*w++ = *++p;
			else if (c == ']' && !class_first)
				in_class = 0;
			class_first = 0;
			continue;
		}
		if (c == '\\') {
			char d = p[1];
			if (!d) {
				*w++ = '\\'; /* regcomp rejects a dangling escape */
				break;
			}
			if (d == '(' || d == ')')
				*w++ = d;
			else {
				*w++ = '\\';
				*w++ = d;
			}
			p++;
			continue;
		}
		if (c == '[') {
			in_class = 1;
			class_first = 1;
			*w++ = c;
			continue;
		}
		switch (c) {
		case '+': case '?': case '{': case '}': case '|':
		case '(': case ')':
			*w++ = '\\'; /* V7 literals; ERE metacharacters */
			*w++ = c;
			continue;
		}
		*w++ = c; /* * . ^ $ and ordinaries pass through */
	}
	*w = 0;
	return out;
}

char *regcmp(const char *pattern, ...)
{
	if (!pattern)
		return 0; /* V7 sets no errno; NULL is the failure surface */
	char *ere = v7_to_ere(pattern);
	if (!ere) {
		errno = ENOMEM;
		return 0;
	}
	regex_t *prog = calloc(1, sizeof *prog);
	if (!prog) {
		free(ere);
		errno = ENOMEM;
		return 0;
	}
	if (regcomp(prog, ere, REG_EXTENDED) != 0) {
		free(prog);
		free(ere);
		return 0; /* invalid pattern: V7 returns NULL */
	}
	free(ere);
	/* The prog is never freed — the V7 surface has no free (header). */
	return (char *)prog;
}

char *regex(const char *prog, const char *string, ...)
{
	if (!prog || !string)
		return 0;
	regmatch_t m;
	if (regexec((const regex_t *)prog, string, 1, &m, 0) != 0)
		return 0; /* no match (or error): V7 returns NULL */
	return (char *)string + m.rm_so;
}
