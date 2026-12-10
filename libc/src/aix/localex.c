/* aixlibc: the __x* locale-object API — AIX's multilocale interface
 * (missing-exports plan, Task 2 / wave 2b).
 *
 * Who imports the family (measured on the importing binaries' loader
 * sections): fsck64 and logredo64 (the JFS2 tools) import all 32 names
 * implemented here — 64 imports, the largest used family (usage analysis
 * §2 #12-43, §3.1); __xstrftime is additionally imported by IBM's
 * libc++.a. The rest of AIX's __x* surface (reg, strfmon, strptime,
 * wcs width, NC collation — 45 more names in the export list) is other
 * families' work, not this sweep.
 *
 * Contract facts:
 * - AIX 7.2's <locale.h> (private reference; the open sysroot headers do
 *   not declare the family) declares it under _ALL_SOURCE +
 *   __MULTILOCALE_API: `typedef void* __xlocale_ptr;` and, per function,
 *   the handle first: e.g. `int __xisalpha(__xlocale_ptr, int)`,
 *   `size_t __xmbrtowc(__xlocale_ptr, wchar_t *, const char *, size_t,
 *   mbstate_t *)`. The prototypes below are hand-declared to those
 *   signatures.
 * - The handle is opaque: AIX locale objects are built from 24-byte
 *   category handles {obj@0, __method, __reserved} over category objects
 *   (_LC_ctype_t 144 bytes, classification mask at +80 —
 *   sysroot/abi/localedef.facts, <sys/localedef.h>). Programs never
 *   inspect the __xlocale_ptr itself; they pass it back.
 * - musl mapping (this libc's locale model, measured in musl 1.2.6's
 *   sources): byte classification is the ASCII-only model (musl's ctype
 *   sources), wide classification the Unicode tables (musl's wctype
 *   tables), strcoll is strcmp, strxfrm the identity copy, wcscoll
 *   wcscmp, mbrtowc/wcrtomb pass ASCII through in the C locale, and
 *   localeconv's C lconv has decimal_point ".". All 32 functions are
 *   thin adapters over the current global locale — the plan's route for
 *   a libc without musl's object model.
 *
 * *(assumed)*:
 * - __xopen_locale returns the C-locale handle for "C"/"POSIX"/NULL and
 *   NULL for any other name: this libc carries no locale archive, so it
 *   cannot open en_US etc. (AIX returns a handle from its archive; no VM
 *   probe yet). The 22 ctype variants and the adapters accept ANY handle
 *   value — including NULL from an unopenable name — and classify/format
 *   through the current locale, so a program that opens a locale we could
 *   not open still gets C-locale behaviour instead of a fault.
 * - mbstate_t: AIX's is `char *` (private wchar.h; the open
 *   bits/alltypes.h carries the same typedef) while musl keeps the state
 *   in an unsigned word behind the pointer; in the C locale the
 *   conversions never use the state, and the partial-sequence state
 *   format of a non-C locale is unverified (same exposure as the public
 *   mbrtowc/wcrtomb).
 * - Divergence from AIX (named as such, not just a mechanism note): a
 *   process that opens two locales gets handle-insensitive results from
 *   the adapters — the current locale governs every handle, where AIX's
 *   adapters would act on the locale object passed in.
 */
#include <ctype.h>
#include <locale.h>
#include <stddef.h>
#include <string.h>
#include <time.h>
#include <wchar.h>
#include <wctype.h>

/* Hand-declared per AIX 7.2 <locale.h> (private reference; see header). */
typedef void *__xlocale_ptr;
__xlocale_ptr __xopen_locale(const char *);
int __xisalnum(__xlocale_ptr, int);
int __xisalpha(__xlocale_ptr, int);
int __xiscntrl(__xlocale_ptr, int);
int __xisdigit(__xlocale_ptr, int);
int __xisgraph(__xlocale_ptr, int);
int __xislower(__xlocale_ptr, int);
int __xisprint(__xlocale_ptr, int);
int __xispunct(__xlocale_ptr, int);
int __xisspace(__xlocale_ptr, int);
int __xisupper(__xlocale_ptr, int);
int __xisxdigit(__xlocale_ptr, int);
int __xiswalnum(__xlocale_ptr, wint_t);
int __xiswalpha(__xlocale_ptr, wint_t);
int __xiswcntrl(__xlocale_ptr, wint_t);
int __xiswdigit(__xlocale_ptr, wint_t);
int __xiswgraph(__xlocale_ptr, wint_t);
int __xiswlower(__xlocale_ptr, wint_t);
int __xiswprint(__xlocale_ptr, wint_t);
int __xiswpunct(__xlocale_ptr, wint_t);
int __xiswspace(__xlocale_ptr, wint_t);
int __xiswupper(__xlocale_ptr, wint_t);
int __xiswxdigit(__xlocale_ptr, wint_t);
struct lconv *__xlocaleconv(__xlocale_ptr);
size_t __xmbrtowc(__xlocale_ptr, wchar_t *, const char *, size_t, mbstate_t *);
int __xstrcoll(__xlocale_ptr, const char *, const char *);
size_t __xstrftime(__xlocale_ptr, char *, size_t, const char *, const struct tm *);
size_t __xstrxfrm(__xlocale_ptr, char *, const char *, size_t);
int __xtolower(__xlocale_ptr, int);
int __xtoupper(__xlocale_ptr, int);
size_t __xwcrtomb(__xlocale_ptr, char *, wchar_t, mbstate_t *);
int __xwcscoll(__xlocale_ptr, const wchar_t *, const wchar_t *);

/* The C-locale locale object: an opaque address. This libc's
 * classification does not vary with the current locale (musl's byte
 * model is ASCII-only, its wide model the Unicode tables), so the
 * handle carries no data — it only identifies "a locale" to the API. */
static char c_locale_object;

__xlocale_ptr __xopen_locale(const char *name)
{
	if (!name || !strcmp(name, "C") || !strcmp(name, "POSIX"))
		return &c_locale_object;
	/* No locale archive on this target: any other name is unopenable
	 * *(assumed)* — see header. */
	return 0;
}

/* ---- the 22 ctype variants: classification through the current
 * locale's tables (musl's ASCII byte model / Unicode wide model). The
 * handle is accepted and ignored: every handle classifies alike, and a
 * NULL/foreign handle (an unopenable locale name) falls back the same
 * way instead of faulting. */
int __xisalnum(__xlocale_ptr l, int c) { (void)l; return isalnum(c); }
int __xisalpha(__xlocale_ptr l, int c) { (void)l; return isalpha(c); }
int __xiscntrl(__xlocale_ptr l, int c) { (void)l; return iscntrl(c); }
int __xisdigit(__xlocale_ptr l, int c) { (void)l; return isdigit(c); }
int __xisgraph(__xlocale_ptr l, int c) { (void)l; return isgraph(c); }
int __xislower(__xlocale_ptr l, int c) { (void)l; return islower(c); }
int __xisprint(__xlocale_ptr l, int c) { (void)l; return isprint(c); }
int __xispunct(__xlocale_ptr l, int c) { (void)l; return ispunct(c); }
int __xisspace(__xlocale_ptr l, int c) { (void)l; return isspace(c); }
int __xisupper(__xlocale_ptr l, int c) { (void)l; return isupper(c); }
int __xisxdigit(__xlocale_ptr l, int c) { (void)l; return isxdigit(c); }
int __xiswalnum(__xlocale_ptr l, wint_t c) { (void)l; return iswalnum(c); }
int __xiswalpha(__xlocale_ptr l, wint_t c) { (void)l; return iswalpha(c); }
int __xiswcntrl(__xlocale_ptr l, wint_t c) { (void)l; return iswcntrl(c); }
int __xiswdigit(__xlocale_ptr l, wint_t c) { (void)l; return iswdigit(c); }
int __xiswgraph(__xlocale_ptr l, wint_t c) { (void)l; return iswgraph(c); }
int __xiswlower(__xlocale_ptr l, wint_t c) { (void)l; return iswlower(c); }
int __xiswprint(__xlocale_ptr l, wint_t c) { (void)l; return iswprint(c); }
int __xiswpunct(__xlocale_ptr l, wint_t c) { (void)l; return iswpunct(c); }
int __xiswspace(__xlocale_ptr l, wint_t c) { (void)l; return iswspace(c); }
int __xiswupper(__xlocale_ptr l, wint_t c) { (void)l; return iswupper(c); }
int __xiswxdigit(__xlocale_ptr l, wint_t c) { (void)l; return iswxdigit(c); }

/* ---- the other 10: thin adapters over the current locale ----
 * __xstrftime goes through this libc's strftime (the AIX wrapper with
 * the %sD/%sT extensions, locale.c), as AIX's own strftime does. */
struct lconv *__xlocaleconv(__xlocale_ptr l) { (void)l; return localeconv(); }
int __xstrcoll(__xlocale_ptr l, const char *a, const char *b)
{ (void)l; return strcoll(a, b); }
size_t __xstrxfrm(__xlocale_ptr l, char *d, const char *s, size_t n)
{ (void)l; return strxfrm(d, s, n); }
int __xtolower(__xlocale_ptr l, int c) { (void)l; return tolower(c); }
int __xtoupper(__xlocale_ptr l, int c) { (void)l; return toupper(c); }
size_t __xmbrtowc(__xlocale_ptr l, wchar_t *wc, const char *s, size_t n, mbstate_t *st)
{ (void)l; return mbrtowc(wc, s, n, st); }
size_t __xwcrtomb(__xlocale_ptr l, char *s, wchar_t wc, mbstate_t *st)
{ (void)l; return wcrtomb(s, wc, st); }
int __xwcscoll(__xlocale_ptr l, const wchar_t *a, const wchar_t *b)
{ (void)l; return wcscoll(a, b); }
/* The forced rename.h maps strftime to musl's __m_strftime; undo it so
 * the call reaches the AIX wrapper (locale.c). */
#undef strftime
size_t strftime(char *restrict, size_t, const char *restrict, const struct tm *restrict);
size_t __xstrftime(__xlocale_ptr l, char *s, size_t n, const char *f, const struct tm *tm)
{ (void)l; return strftime(s, n, f, tm); }
