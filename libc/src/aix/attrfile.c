/* aixlibc: the AF* attribute-file API — AIX's record-file interface
 * (missing-exports plan, Task 3 / wave 2c).
 *
 * Who imports the family (measured on the importers' loader sections):
 * the four JFS2 helpers (chfs64/defragfs/fsck64/logredo64, usage analysis
 * §2 #4-8) import AFopen/AFnxtrec/AFgetatr/AFclose/_AF_rmutex from
 * libc.a(shr_64.o), and IBM's libwlm.a(shr_64.o) imports
 * AFopen/AFnxtrec/AFgetatr/AFclose/AFgetrec/AFrewind. The open sysroot
 * headers do not carry the family; the prototypes and struct layouts
 * below are hand-declared to AIX 7.2's IN/AFdefs.h (private reference;
 * names, signatures and layout are interface facts). IN/AFdefs.h also
 * declares AFfndrec/AFclear/AFreadStr (and AIX's export list carries
 * AFnxtrec2) — nothing in private/ imports those; they stay unexported
 * (the missing-count gate is exactly -7).
 *
 * Contract facts (IN/AFdefs.h):
 * - struct ATTR { char *AT_name; char *AT_value; }; struct AFILE
 *   { FILE *AF_iop; int AF_rsiz; int AF_natr; char *AF_cbuf;
 *     char *AF_dbuf; ATTR_t AF_catr; ATTR_t AF_datr; }.
 * - Prototypes: AFopen(char *filename, int maxrecsiz, int maxnumatr),
 *   AFclose(AFILE_t), AFrewind(AFILE_t), AFnxtrec(AFILE_t),
 *   AFgetrec(AFILE_t, char *name), AFgetatr(ATTR_t, char *name).
 * - AIX's export list (sysroot/libs/libc.a/shr_64.o.exports) classes the
 *   six functions DS and _AF_rmutex RW (data); the JFS2 helpers import
 *   _AF_rmutex as data (one R_POS 64 relocation storing its address in
 *   a .data slot — measured on fsck64's loader section).
 *
 * *(assumed)* — the header documents the interface but not the behaviour;
 * every choice below beyond the facts is an assumption, to be tightened
 * by the VM/IBM-command work (the plan's route; no attribute-file oracle
 * exists on this host):
 * - Record format: a text file, one record per line (at most maxrecsiz-1
 *   characters; longer lines are truncated — fgets semantics, the rest
 *   of an over-long line would start as the next record). Lines whose
 *   first non-blank character is '*' are comments; blank lines (only
 *   blanks/newlines) are skipped by the iteration. A record is a run of
 *   whitespace-separated tokens; each token is name=value (split at the
 *   first '=') or a bare name with an empty value. C escape sequences
 *   (\n \t \r \b \f \v \\ \" \'; an unknown escape keeps the backslash
 *   and the character) are decoded in place in names and values, so a
 *   value can carry characters a raw token cannot.
 * - Attribute arrays: AFnxtrec returns the current record's attributes
 *   as a NULL-name-terminated array of at most maxnumatr entries (further
 *   tokens on a line are dropped). The array is af->AF_catr, reused by
 *   every call: a record pointer is valid only until the next
 *   AFnxtrec/AFgetrec/AFrewind (the strtok/getgrent pattern).
 * - AF_catr is the current record's attributes; AF_datr is left NULL
 *   (a second record slot in AIX's struct — no documented use, nothing
 *   observable here needs it); AF_dbuf likewise (no documented use).
 * - Error conventions: AFopen returns NULL on an unopenable file or a
 *   bad argument (errno from fopen / EINVAL; maxrecsiz below 2 is bad,
 *   since fgets with a 1-byte buffer reads nothing and the record loop
 *   would never advance), AFclose returns 0 on
 *   success and EOF on failure (fclose error, or NULL handle -> EOF
 *   with errno EINVAL), AFrewind returns 0 except for a NULL handle
 *   (rewind clears the error indicator per C99, so stream state cannot
 *   fail it), AFnxtrec returns NULL at end of file, AFgetatr/AFgetrec
 *   return NULL when no attribute/record carries the name. AIX's exact
 *   codes are undocumented.
 * - _AF_rmutex: AIX exports it as RW data; its type and size are
 *   undocumented. Shape chosen: a pthread mutex in the AIX pthread
 *   model (64 bytes, static-initialiser flag word[1]=2 —
 *   libc/abi/pthread_objects.facts), so a helper that locks it through
 *   this libc's pthread implementation operates on a valid, ready
 *   object; a single-holder spin lock (recursion unverified). The AF*
 *   functions here do not lock it: this libc is single-threaded inside
 *   (build.sh), and the symbol exists for the importers.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Hand-declared per IN/AFdefs.h (AIX 7.2, private reference; see header). */
struct ATTR {
	char *AT_name;
	char *AT_value;
};
typedef struct ATTR *ATTR_t;
struct AFILE {
	FILE *AF_iop;
	int AF_rsiz;
	int AF_natr;
	char *AF_cbuf;
	char *AF_dbuf;
	ATTR_t AF_catr;
	ATTR_t AF_datr;
};
typedef struct AFILE *AFILE_t;

AFILE_t AFopen(char *filename, int maxrecsiz, int maxnumatr);
int AFclose(AFILE_t af);
int AFrewind(AFILE_t af);
ATTR_t AFnxtrec(AFILE_t af);
ATTR_t AFgetrec(AFILE_t af, char *name);
char *AFgetatr(ATTR_t at, char *name);

/* _AF_rmutex: RW data export (see header — *(assumed)* mutex shape). */
long _AF_rmutex[8] = { [1] = 2 };

/* Token/line separators: blanks split tokens; newline and carriage
 * return end the line (a record is one line). */
static int af_sep(char c)
{
	return c == 0 || c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

/* In-place C-escape decode (see header for the sequence set). */
static void af_unescape(char *s)
{
	char *r = s, *w = s;
	while (*r) {
		if (*r == '\\' && r[1]) {
			char c = r[1];
			switch (c) {
			case 'n': *w++ = '\n'; break;
			case 't': *w++ = '\t'; break;
			case 'r': *w++ = '\r'; break;
			case 'b': *w++ = '\b'; break;
			case 'f': *w++ = '\f'; break;
			case 'v': *w++ = '\v'; break;
			case '\\': *w++ = '\\'; break;
			case '"': *w++ = '"'; break;
			case '\'': *w++ = '\''; break;
			default: *w++ = '\\'; *w++ = c; break;
			}
			r += 2;
		} else
			*w++ = *r++;
	}
	*w = 0;
}

/* The empty value a bare token (no '=') carries. */
static const char af_empty[] = "";

/* Parse the line in af->AF_cbuf into af->AF_catr. Returns the record, or
 * NULL when the line is blank or a comment (the caller keeps reading). */
static ATTR_t af_parse(AFILE_t af)
{
	char *p = af->AF_cbuf;
	int n = 0;
	while (*p && af_sep(*p))
		p++;
	if (!*p || *p == '*')
		return 0; /* blank line, or a comment line */
	for (;;) {
		while (*p && af_sep(*p))
			p++;
		if (!*p)
			break;
		char *tok = p;
		while (*p && !af_sep(*p))
			p++;
		char c = *p;
		*p = 0;
		if (c)
			p++; /* step over the separator */
		if (n < af->AF_natr) { /* further tokens are dropped */
			char *eq = strchr(tok, '=');
			if (eq) {
				*eq = 0;
				af->AF_catr[n].AT_name = tok;
				af->AF_catr[n].AT_value = eq + 1;
			} else {
				af->AF_catr[n].AT_name = tok;
				af->AF_catr[n].AT_value = (char *)af_empty;
			}
			af_unescape(af->AF_catr[n].AT_name);
			if (eq)
				af_unescape(af->AF_catr[n].AT_value);
			n++;
		}
	}
	af->AF_catr[n].AT_name = 0; /* NULL-name terminator */
	af->AF_catr[n].AT_value = 0;
	return af->AF_catr;
}

AFILE_t AFopen(char *filename, int maxrecsiz, int maxnumatr)
{
	if (!filename || maxrecsiz < 2 || maxnumatr <= 0) {
		errno = EINVAL;
		return 0;
	}
	FILE *iop = fopen(filename, "r");
	if (!iop)
		return 0; /* errno from fopen */
	AFILE_t af = calloc(1, sizeof *af);
	if (!af) {
		fclose(iop);
		errno = ENOMEM;
		return 0;
	}
	af->AF_iop = iop;
	af->AF_rsiz = maxrecsiz;
	af->AF_natr = maxnumatr;
	af->AF_cbuf = malloc((size_t)maxrecsiz);
	af->AF_catr = calloc((size_t)maxnumatr + 1, sizeof(struct ATTR));
	if (!af->AF_cbuf || !af->AF_catr) {
		free(af->AF_cbuf);
		free(af->AF_catr);
		free(af);
		fclose(iop);
		errno = ENOMEM;
		return 0;
	}
	return af;
}

int AFclose(AFILE_t af)
{
	if (!af) {
		errno = EINVAL;
		return EOF;
	}
	int rc = 0;
	if (fclose(af->AF_iop) != 0)
		rc = EOF;
	free(af->AF_cbuf);
	free(af->AF_catr);
	free(af);
	return rc;
}

int AFrewind(AFILE_t af)
{
	if (!af) {
		errno = EINVAL;
		return EOF;
	}
	rewind(af->AF_iop); /* clears the error indicator (C99), so it cannot fail */
	return 0;
}

ATTR_t AFnxtrec(AFILE_t af)
{
	if (!af)
		return 0;
	for (;;) {
		if (!fgets(af->AF_cbuf, af->AF_rsiz, af->AF_iop))
			return 0; /* end of file */
		ATTR_t rec = af_parse(af);
		if (rec)
			return rec; /* blank/comment line: keep reading */
	}
}

char *AFgetatr(ATTR_t at, char *name)
{
	if (!at || !name)
		return 0;
	for (; at->AT_name; at++)
		if (!strcmp(at->AT_name, name))
			return at->AT_value;
	return 0;
}

ATTR_t AFgetrec(AFILE_t af, char *name)
{
	if (!af || !name)
		return 0;
	if (AFrewind(af) != 0)
		return 0;
	for (;;) {
		ATTR_t rec = AFnxtrec(af);
		if (!rec)
			return 0;
		if (AFgetatr(rec, name))
			return rec;
	}
}
