/* m3localex: the __x* locale-object/ctype sweep — wave 2b (missing-exports
 * plan, Task 2).
 *
 * Purpose: fsck64 and logredo64 (the JFS2 tools) import all 32 names of
 * this family from libc.a(shr_64.o) — 64 imports, the largest used family
 * (usage analysis §2 #12-43, §3.1); __xstrftime is additionally imported
 * by IBM's libc++.a. The family is AIX's multilocale interface: functions
 * operating on a locale object handle (__xlocale_ptr, an opaque void* per
 * AIX 7.2's <locale.h> — the open sysroot headers do not declare it, so
 * the probe hand-declares the prototypes too).
 *
 * Checks (C locale — the behaviour the JFS2 tools need; the family is a
 * thin adapter over the current locale, see libc/src/aix/localex.c):
 * - __xopen_locale("C"/"POSIX") -> a handle; an unopenable name -> NULL
 *   *(assumed)*: AIX returns a handle from its locale archive, which this
 *   libc does not carry; no VM probe yet.
 * - The 22 ctype variants classify through the handle: one positive and
 *   one negative case each (ASCII byte model / Unicode wide model — musl's
 *   own classification).
 * - __xtolower/__xtoupper case-map; NULL/foreign handles fall back to the
 *   current locale's classification (defensive *(assumed)*).
 * - __xstrcoll/__xwcscoll order like strcmp/wcscmp (C-locale collation);
 *   __xstrxfrm is the identity (C locale); __xstrftime formats a fixed
 *   struct tm; __xmbrtowc/__xwcrtomb round-trip ASCII through an
 *   mbstate_t; __xlocaleconv reports the C lconv (decimal_point ".").
 *
 * Build and run (link the archive directly, as for the m3wave1 probe):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/m3localex.c \
 *       -o /tmp/m3localex build/libc/libc.a
 *   AIXEMU_LIB=build/libc timeout 30 aixemu/aixemu /tmp/m3localex
 * RED before localex.c: the -nostdlib link fails — the sysroot's link-only
 * stub libc.a masks the gap under the default link, so add -nostdlib:
 *   build/aixkit/bin/aix-cc -O1 -nostdlib tests/aixemu/progs/m3localex.c \
 *       build/sysroot/usr/lib/crt0_64.o build/libc/libc.a \
 *       build/sysroot/usr/lib/libgcc.a -o /tmp/m3localex
 *   -> undefined reference to `.__xopen_locale' and the other 31 names
 * and the stub-linked binary fails to load under AIXEMU_LIB=build/libc:
 *   "__xopen_locale not exported by libc.a(shr_64.o)".
 */
#include <stdio.h>
#include <string.h>
#include <locale.h>
#include <time.h>
#include <wchar.h>

/* Hand-declared per AIX 7.2 <locale.h> (private reference): the family is
 * not in the open sysroot headers; signatures as recorded in
 * libc/src/aix/localex.c. */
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

static int fails;
static void chk(int ok, const char *what)
{
	if (!ok) {
		printf("FAIL %s\n", what);
		fails++;
	}
}

/* One ctype variant: positive and negative case. */
#define CHK_XIS(fn, pos, neg, name) \
	chk((fn)(loc, pos), name " positive"); \
	chk(!(fn)(loc, neg), name " negative")

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);

	__xlocale_ptr loc = __xopen_locale("C");
	chk(loc != 0, "__xopen_locale(\"C\") gives a handle");
	chk(__xopen_locale("POSIX") != 0, "__xopen_locale(\"POSIX\") gives a handle");

	/* ---- the 22 ctype variants ---- */
	CHK_XIS(__xisalnum, 'a', '#', "__xisalnum");
	CHK_XIS(__xisalpha, 'a', '1', "__xisalpha");
	CHK_XIS(__xiscntrl, '\t', 'a', "__xiscntrl");
	CHK_XIS(__xisdigit, '7', 'a', "__xisdigit");
	CHK_XIS(__xisgraph, 'a', ' ', "__xisgraph");
	CHK_XIS(__xislower, 'a', 'A', "__xislower");
	CHK_XIS(__xisprint, 'a', '\t', "__xisprint");
	CHK_XIS(__xispunct, '#', 'a', "__xispunct");
	CHK_XIS(__xisspace, ' ', 'a', "__xisspace");
	CHK_XIS(__xisupper, 'A', 'a', "__xisupper");
	CHK_XIS(__xisxdigit, 'f', 'g', "__xisxdigit");
	CHK_XIS(__xiswalnum, L'a', L'#', "__xiswalnum");
	CHK_XIS(__xiswalpha, L'a', L'1', "__xiswalpha");
	CHK_XIS(__xiswcntrl, L'\t', L'a', "__xiswcntrl");
	CHK_XIS(__xiswdigit, L'7', L'a', "__xiswdigit");
	CHK_XIS(__xiswgraph, L'a', L' ', "__xiswgraph");
	CHK_XIS(__xiswlower, L'a', L'A', "__xiswlower");
	CHK_XIS(__xiswprint, L'a', L'\t', "__xiswprint");
	CHK_XIS(__xiswpunct, L'#', L'a', "__xiswpunct");
	CHK_XIS(__xiswspace, L' ', L'a', "__xiswspace");
	CHK_XIS(__xiswupper, L'A', L'a', "__xiswupper");
	CHK_XIS(__xiswxdigit, L'f', L'g', "__xiswxdigit");
	chk(!__xisalpha(loc, -1), "__xisalpha(EOF)==0");

	/* ---- case maps ---- */
	chk(__xtolower(loc, 'A') == 'a' && __xtolower(loc, 'a') == 'a'
	    && __xtolower(loc, '1') == '1', "__xtolower");
	chk(__xtoupper(loc, 'a') == 'A' && __xtoupper(loc, 'A') == 'A'
	    && __xtoupper(loc, '1') == '1', "__xtoupper");

	/* ---- collation / transformation ---- */
	chk(__xstrcoll(loc, "a", "b") < 0 && __xstrcoll(loc, "b", "a") > 0
	    && __xstrcoll(loc, "a", "a") == 0, "__xstrcoll order");
	chk(__xwcscoll(loc, L"a", L"b") < 0 && __xwcscoll(loc, L"b", L"a") > 0
	    && __xwcscoll(loc, L"a", L"a") == 0, "__xwcscoll order");
	char xbuf[16] = {0};
	size_t xn = __xstrxfrm(loc, xbuf, "hello", sizeof xbuf);
	/* C-locale strxfrm is the identity *(assumed)* for the exact form. */
	chk(xn == 5 && !memcmp(xbuf, "hello", 5), "__xstrxfrm identity");

	/* ---- strftime: a fixed struct tm, no timezone involved ---- */
	struct tm t = {0};
	t.tm_year = 70; t.tm_mon = 0; t.tm_mday = 2;
	t.tm_hour = 3; t.tm_min = 4; t.tm_sec = 5;
	t.tm_wday = 5; t.tm_yday = 1;
	char sbuf[64];
	size_t sn = __xstrftime(loc, sbuf, sizeof sbuf, "%Y-%m-%d %H:%M:%S", &t);
	chk(sn == 19 && !strcmp(sbuf, "1970-01-02 03:04:05"), "__xstrftime");
	sn = __xstrftime(loc, sbuf, sizeof sbuf, "%sD %sT", &t);
	chk(sn == 14 && !strcmp(sbuf, "01/02/70 03:04"),
	    "__xstrftime reaches the AIX %sD/%sT wrapper (C locale)");

	/* ---- multibyte round-trip through an mbstate_t ---- */
	mbstate_t st = {0};
	wchar_t wc = 0;
	size_t mn = __xmbrtowc(loc, &wc, "x", 1, &st);
	chk(mn == 1 && wc == L'x', "__xmbrtowc");
	char obuf[4] = {0};
	mbstate_t st2 = {0};
	size_t wn = __xwcrtomb(loc, obuf, L'x', &st2);
	chk(wn == 1 && obuf[0] == 'x', "__xwcrtomb");

	/* ---- localeconv: the C lconv ---- */
	struct lconv *lc = __xlocaleconv(loc);
	chk(lc && lc->decimal_point && !strcmp(lc->decimal_point, "."),
	    "__xlocaleconv decimal_point");
	chk(lc && lc->thousands_sep && !lc->thousands_sep[0],
	    "__xlocaleconv thousands_sep empty");

	/* ---- a second locale: best-effort *(assumed)* ---- */
	/* This libc carries no locale archive: an unopenable name gives NULL
	 * (AIX would return a handle). Classification through a NULL/foreign
	 * handle must still work (the functions adapt over the current
	 * locale). */
	__xlocale_ptr loc2 = __xopen_locale("en_US");
	chk(loc2 == 0, "__xopen_locale(\"en_US\")==NULL *(assumed)*");
	chk(__xisalpha(0, 'a') && !__xisalpha(0, '1'),
	    "ctype through a NULL handle falls back");
	chk(__xtolower(0, 'A') == 'a', "case map through a NULL handle");

	if (fails) {
		printf("FAIL m3localex (%d)\n", fails);
		return 1;
	}
	printf("OK m3localex\n");
	return 0;
}
