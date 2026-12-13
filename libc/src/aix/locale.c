/* aixlibc: the locale data AIX programs read directly.
 *
 * AIX's <ctype.h> and <stdlib.h> macros compiled into programs read the
 * current LC_CTYPE and CHARMAP objects through the handles __lc_ctype and
 * __lc_charmap (or the pointers __lc_ctype_ptr/__lc_charmap_ptr): the class
 * mask table and case maps for c in 0..256, and MB_CUR_MAX. Layouts are in
 * sysroot/abi/localedef.facts. The tables are built from musl's own
 * classification at start-up and refreshed by setlocale(). Other categories'
 * handles exist (programs may take their address) but are not populated. */
#include <ctype.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <time.h>
#include "locale_impl.h"
#undef setlocale

/* class bits (localedef.facts) */
enum {
	A_ALPHA = 0x1, A_ALNUM = 0x2, A_BLANK = 0x4, A_CNTRL = 0x8, A_DIGIT = 0x10, A_GRAPH = 0x20,
	A_LOWER = 0x40, A_PRINT = 0x80, A_PUNCT = 0x100, A_SPACE = 0x200, A_UPPER = 0x400,
	A_XDIGIT = 0x800,
};

struct objhdl { void *obj, *method, *pad; };   /* 24 bytes (64-bit); 12 at 32-bit */

#ifdef __64BIT__
/* _LC_ctype_t, 144 bytes */
struct lc_ctype {
	char core[56];
	int min_wc, max_wc;          /* 56, 60 */
	const int *upper, *lower;    /* 64, 72 (wchar_t is 4 bytes) */
	const unsigned *mask;        /* 80 */
	const unsigned *qmask;       /* 88 */
	const unsigned char *qidx;   /* 96 */
	unsigned char nclasses;      /* 104 */
	void *classnms;              /* 112 */
	void *loc_rec, *pad;         /* 120, 128 */
	char pad2[8];
};
_Static_assert(sizeof(struct lc_ctype) == 144, "_LC_ctype_t");
_Static_assert(__builtin_offsetof(struct lc_ctype, mask) == 80, "mask");

/* _LC_charmap_t, 160 bytes */
struct lc_charmap {
	char core[96];
	const char *csname;          /* 96 */
	size_t mb_cur_max;           /* 104 */
	size_t mb_cur_min;           /* 112 */
	unsigned char max_disp_width;/* 120 */
	const unsigned char *cstab;  /* 128 */
	void *loc_rec, *meth, *data; /* 136.. */
};
_Static_assert(sizeof(struct lc_charmap) == 160, "_LC_charmap_t");
_Static_assert(__builtin_offsetof(struct lc_charmap, mb_cur_max) == 104, "mb_cur_max");
#else
/* 32-bit measurements (M5 task 3: abicheck -m32 against the AIX 7.2
 * reference headers, sys/localedef.h): _LC_ctype_t 80 bytes, _LC_charmap_t
 * 108 bytes. wchar_t is 2 bytes at 32-bit, so min/max_wc are wchar_t and
 * the upper/lower case tables below must be wchar_t-wide too (the program
 * macros read them as wchar_t). */
struct lc_ctype {
	char core[36];
	wchar_t min_wc, max_wc;      /* 36, 38 */
	const wchar_t *upper, *lower;/* 40, 44 */
	const unsigned *mask;        /* 48 */
	const unsigned *qmask;       /* 52 */
	const unsigned char *qidx;   /* 56 */
	unsigned char nclasses;      /* 60 */
	void *classnms;              /* 64 */
	void *loc_rec, *meth, *data; /* 68, 72, 76 */
};
_Static_assert(sizeof(struct lc_ctype) == 80, "_LC_ctype_t (32-bit)");
_Static_assert(__builtin_offsetof(struct lc_ctype, mask) == 48, "mask");

struct lc_charmap {
	char core[76];
	const char *csname;          /* 76 */
	size_t mb_cur_max;           /* 80 (size_t is 4 bytes at 32-bit) */
	size_t mb_cur_min;           /* 84 */
	unsigned char max_disp_width;/* 88 */
	const unsigned char *cstab;  /* 92 */
	void *loc_rec, *meth, *data; /* 96, 100, 104 */
};
_Static_assert(sizeof(struct lc_charmap) == 108, "_LC_charmap_t (32-bit)");
_Static_assert(__builtin_offsetof(struct lc_charmap, mb_cur_max) == 80, "mb_cur_max");
#endif

/* Index 256 is valid for the macros (_VALC: 0 <= c <= 256); keep it zero. */
static unsigned ctype_mask[257 + 1];
#ifdef __64BIT__
static int ctype_upper[257 + 1], ctype_lower[257 + 1];
#else
static wchar_t ctype_upper[257 + 1], ctype_lower[257 + 1];
#endif
static const unsigned qmask_none[1];
static const unsigned char qidx_none[1];
static struct lc_ctype ctype_obj = {
	.min_wc = 0, .max_wc = 255, .upper = ctype_upper, .lower = ctype_lower, .mask = ctype_mask,
	.qmask = qmask_none, .qidx = qidx_none,
};
static struct lc_charmap charmap_obj = {
	.csname = "ISO8859-1", .mb_cur_max = 1, .mb_cur_min = 1, .max_disp_width = 1,
};

struct objhdl __lc_ctype = {&ctype_obj}, __lc_charmap = {&charmap_obj};
struct objhdl __lc_collate, __lc_monetary, __lc_numeric, __lc_time, __lc_resp, __lc_locale;
struct objhdl *__lc_ctype_ptr = &__lc_ctype, *__lc_charmap_ptr = &__lc_charmap;
struct objhdl *__lc_collate_ptr = &__lc_collate, *__lc_monetary_ptr = &__lc_monetary;
struct objhdl *__lc_numeric_ptr = &__lc_numeric, *__lc_time_ptr = &__lc_time;
struct objhdl *__lc_resp_ptr = &__lc_resp, *__lc_locale_ptr = &__lc_locale;

static void refresh(void)
{
	/* Single-byte classification of the current locale (musl's C and
	 * C.UTF-8 classify bytes 128-255 as nothing). */
	for (int c = 0; c < 256; c++) {
		unsigned m = 0;
		if (isalpha(c)) m |= A_ALPHA;
		if (isalnum(c)) m |= A_ALNUM;
		if (isblank(c)) m |= A_BLANK;
		if (iscntrl(c)) m |= A_CNTRL;
		if (isdigit(c)) m |= A_DIGIT;
		if (isgraph(c)) m |= A_GRAPH;
		if (islower(c)) m |= A_LOWER;
		if (isprint(c)) m |= A_PRINT;
		if (ispunct(c)) m |= A_PUNCT;
		if (isspace(c)) m |= A_SPACE;
		if (isupper(c)) m |= A_UPPER;
		if (isxdigit(c)) m |= A_XDIGIT;
		ctype_mask[c] = m;
		ctype_upper[c] = toupper(c);
		ctype_lower[c] = tolower(c);
	}
	int utf8 = MB_CUR_MAX > 1;
	charmap_obj.mb_cur_max = utf8 ? 4 : 1;
	charmap_obj.max_disp_width = utf8 ? 2 : 1;
	charmap_obj.csname = utf8 ? "UTF-8" : "ISO8859-1";
}

hidden void __aix_locale_init(void)
{
	refresh();
}

size_t __getmbcurmax(void)
{
	return MB_CUR_MAX;
}

int __ctype_init(void)
{
	refresh();
	return 0;
}

char *__m_setlocale(int, const char *);

char *setlocale(int cat, const char *name)
{
	char *r = __m_setlocale(cat, name);
	if (r && name && (cat == LC_ALL || cat == LC_CTYPE))
		refresh();
	return r;
}

/* AIX strftime also has %sD and %sT, the locale's short date and short time
 * (in the C locale %m/%d/%y and %H:%M); musl's strftime does the rest. */
#undef strftime
size_t __m_strftime(char *restrict, size_t, const char *restrict, const struct tm *restrict);

size_t strftime(char *restrict s, size_t n, const char *restrict f, const struct tm *restrict tm)
{
	if (!strstr(f, "%sD") && !strstr(f, "%sT"))
		return __m_strftime(s, n, f, tm);
	size_t len = strlen(f);
	char *g = malloc(len * 4 + 1), *q = g;
	if (!g)
		return 0;
	for (const char *p = f; *p;) {
		if (p[0] == '%' && p[1] == '%') {
			*q++ = *p++;
			*q++ = *p++;
		} else if (p[0] == '%' && p[1] == 's' && (p[2] == 'D' || p[2] == 'T')) {
			const char *r = p[2] == 'D' ? "%m/%d/%y" : "%H:%M";
			while (*r)
				*q++ = *r++;
			p += 3;
		} else {
			*q++ = *p++;
		}
	}
	*q = 0;
	size_t r = __m_strftime(s, n, g, tm);
	free(g);
	return r;
}
