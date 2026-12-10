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
 * AIX-layout regex_t this libc's headers stage) behind the regcmp
 * surface.
 *
 * *(assumed)* — the mapping below is ours, follows the published
 * SVR4/AIX regcmp dialect, and is pinned by
 * tests/aixemu/progs/m3wave3.c; AIX's exact behaviour is unrecorded
 * on this host:
 * - regcmp compiles the concatenation of all its string arguments up
 *   to the terminating (char *)0.
 * - Pattern translation (regcmp -> POSIX ERE):
 *   * . [..] [^..] ^ $ + {m} {m,} {m,n} and ( ) keep their meaning
 *     and pass through (musl without REG_NEWLINE anchors ^ $ to the
 *     string);
 *   (re)$n (n = 0..9) is a group whose matched text regex copies to
 *     its (n+1)th argument after the subject; $n is dropped from the
 *     ERE;
 *   ? and | are not regcmp operators, so they are escaped as literals;
 *   \c is the literal c (ERE reads it the same way); a trailing
 *     backslash passes through and regcomp rejects the pattern
 *     (regcmp returns NULL).
 *   Inside [...], characters copy through; \ consumes the next
 *     character too; ] is literal as the first character, also right
 *     after a leading ^ (the POSIX first-] rule). In-class escapes
 *     beyond this are unverified.
 * - The token regcmp returns is one malloc'd block holding the ERE
 *   text and the $n map, so free(token) releases it completely (the
 *   documented regcmp lifetime). regex recompiles it on each call and
 *   frees the engine state before returning; regcmp compiles once to
 *   reject an invalid pattern (NULL, errno untouched).
 * - regex reads output arguments only up to the highest $n the
 *   pattern names, so callers whose patterns request no capture may
 *   pass anything in the vararg registers (csum's call sites pass
 *   computed values there). An unmatched captured group stores "".
 * - regex returns a pointer to the first character after the match
 *   and sets __loc1 to the match start (the SVR4 libgen contract), or
 *   returns NULL for no match; a regexec error also maps to NULL.
 */
#include <errno.h>
#include <regex.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* Hand-declared per AIX 7.2 <libgen.h> (private reference; see header). */
char *regcmp(const char *, ...);
char *regex(const char *, const char *, ...);

/* Where the last successful regex match began (the SVR4 libgen
 * contract; AIX exports __loc1 as data). */
char *__loc1;

/* The compiled token: one malloc'd block, so free(token) releases all
 * of it. map[g] is the $n output slot of ERE group g (1-based), or
 * NOCAP; the ERE text follows the map. */
#define NOCAP 0xff
struct v7prog {
	unsigned ngrp;
	unsigned char *map; /* points into this block */
	char ere[];
};

/* Translate a regcmp pattern to POSIX ERE (the mapping in the header)
 * into a freshly allocated token. Returns NULL on allocation failure. */
static struct v7prog *v7_to_ere(const char *pat)
{
	size_t n = strlen(pat);
	/* Every input byte emits at most two; groups <= n. */
	struct v7prog *t = malloc(sizeof *t + 2 * n + 1 + n + 1);
	unsigned *stack = malloc((n + 1) * sizeof *stack);
	if (!t || !stack) {
		free(t);
		free(stack);
		return 0;
	}
	t->map = (unsigned char *)t->ere + 2 * n + 1;
	memset(t->map, NOCAP, n + 1);
	t->ngrp = 0;
	unsigned depth = 0;
	char *w = t->ere;
	int in_class = 0, class_first = 0;
	for (const char *p = pat; *p; p++) {
		char c = *p;
		if (in_class) {
			*w++ = c;
			if (c == '^' && class_first == 2) {
				class_first = 1; /* ] right after [^ is literal too */
				continue;
			}
			if (c == '\\' && p[1])
				*w++ = *++p;
			else if (c == ']' && !class_first)
				in_class = 0;
			class_first = 0;
			continue;
		}
		switch (c) {
		case '\\':
			if (!p[1]) {
				*w++ = '\\'; /* regcomp rejects a dangling escape */
				goto done;
			}
			*w++ = '\\'; /* \c is the literal c */
			*w++ = *++p;
			continue;
		case '[':
			in_class = 1;
			class_first = 2;
			*w++ = c;
			continue;
		case '(':
			stack[depth++] = ++t->ngrp;
			*w++ = c;
			continue;
		case ')':
			*w++ = c; /* unbalanced: regcomp rejects it */
			if (depth) {
				unsigned g = stack[--depth];
				if (p[1] == '$' && p[2] >= '0' && p[2] <= '9') {
					t->map[g] = p[2] - '0';
					p += 2;
				}
			}
			continue;
		case '?': case '|':
			*w++ = '\\'; /* not regcmp operators; ERE metacharacters */
			*w++ = c;
			continue;
		}
		*w++ = c; /* * + {m,n} . ^ $ and ordinaries pass through */
	}
done:
	*w = 0;
	free(stack);
	return t;
}

static int compile(const struct v7prog *t, regex_t *re)
{
	return regcomp(re, t->ere, REG_EXTENDED);
}

char *regcmp(const char *pattern, ...)
{
	if (!pattern)
		return 0; /* V7 sets no errno; NULL is the failure surface */
	/* The pattern is the concatenation of every argument up to the
	 * terminating NULL. */
	va_list ap;
	size_t len = strlen(pattern);
	const char *s;
	va_start(ap, pattern);
	while ((s = va_arg(ap, const char *)))
		len += strlen(s);
	va_end(ap);
	char *pat = malloc(len + 1);
	if (!pat) {
		errno = ENOMEM;
		return 0;
	}
	char *w = pat;
	size_t k = strlen(pattern);
	memcpy(w, pattern, k);
	w += k;
	va_start(ap, pattern);
	while ((s = va_arg(ap, const char *))) {
		k = strlen(s);
		memcpy(w, s, k);
		w += k;
	}
	va_end(ap);
	*w = 0;

	struct v7prog *t = v7_to_ere(pat);
	free(pat);
	if (!t) {
		errno = ENOMEM;
		return 0;
	}
	/* Validate now; regex recompiles, so the token holds no engine
	 * allocations and free(token) is a complete release. */
	regex_t re;
	if (compile(t, &re) != 0) {
		free(t);
		return 0; /* invalid pattern: V7 returns NULL */
	}
	regfree(&re);
	return (char *)t;
}

char *regex(const char *prog, const char *string, ...)
{
	const struct v7prog *t = (const struct v7prog *)prog;
	if (!t || !string)
		return 0;
	regex_t re;
	if (compile(t, &re) != 0)
		return 0;
	size_t nm = t->ngrp + 1;
	regmatch_t *m = malloc(nm * sizeof *m);
	if (!m) {
		regfree(&re);
		errno = ENOMEM;
		return 0;
	}
	char *ret = 0;
	if (regexec(&re, string, nm, m, 0) == 0) {
		/* Read output arguments only as far as the pattern asks. */
		int top = -1;
		for (unsigned g = 1; g <= t->ngrp; g++)
			if (t->map[g] != NOCAP && t->map[g] > top)
				top = t->map[g];
		char *out[10];
		va_list ap;
		va_start(ap, string);
		for (int i = 0; i <= top; i++)
			out[i] = va_arg(ap, char *);
		va_end(ap);
		for (unsigned g = 1; g <= t->ngrp; g++) {
			if (t->map[g] == NOCAP || !out[t->map[g]])
				continue;
			char *o = out[t->map[g]];
			size_t k = 0;
			if (m[g].rm_so >= 0) {
				k = m[g].rm_eo - m[g].rm_so;
				memcpy(o, string + m[g].rm_so, k);
			}
			o[k] = 0;
		}
		__loc1 = (char *)string + m[0].rm_so;
		ret = (char *)string + m[0].rm_eo;
	}
	free(m);
	regfree(&re);
	return ret; /* no match (or error): V7 returns NULL */
}
