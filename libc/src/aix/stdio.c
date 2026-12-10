/* aixlibc: AIX's FILE, mapped onto musl streams.
 *
 * AIX programs use the FILE of AIX's <stdio.h> (64-bit: 88 bytes,
 * sysroot/abi/stdio-file.facts; 32-bit: 32 bytes with a different field
 * order, sysroot/abi/abi32.md): stdin/stdout/stderr are &_iob[0..2], and
 * the getc/putc macros compiled into programs work on _ptr/_cnt/_flag
 * directly, calling __filbuf/__flsbuf when _cnt runs out. Each AIX FILE
 * here fronts a musl stream (64-bit: kept in a slot AIX leaves unused;
 * 32-bit: the FILE has no unused field, so a side table maps it) and keeps
 * _cnt at 0, so every macro getc/putc reaches __filbuf/__flsbuf; _flag
 * carries the EOF and error bits and _file the descriptor. Compiled without
 * the __m_ renames (AIXLIBC_STDIO_C), so `fputc` here is the exported
 * wrapper and `__m_fputc` musl's function. */
#include <stdarg.h>
#include <stdlib.h>
#include <wchar.h>
#include "stdio_impl.h"
#undef __m_feof
#undef __m_ferror
#undef __m_getc_unlocked
#undef __m_putc_unlocked

/* AIX _flag bits (stdio-file.facts) */
#define A_IOREAD 0x1
#define A_IOWRT 0x2
#define A_IOEOF 0x10
#define A_IOERR 0x20
#define A_IORW 0x80

#define F(ret, name, params, args) ret __m_##name params;
#define V(name, params, args) void __m_##name params;
#define O(name, params, args) FILE *__m_##name params;
#define R(name)
#include "stdio.list.h"
#undef F
#undef V
#undef O
#undef R
int __m_fprintf(FILE *, const char *, ...);
FILE *__m_freopen(const char *, const char *, FILE *);
#if !defined(__64BIT__)
wint_t __m_fgetwc(FILE *);
wint_t __m_getwc(FILE *);
#endif
size_t __m___fpending(FILE *);
int __m___fsetlocking(FILE *, int);
int __m___fpurge(FILE *);

extern FILE __stdin_FILE, __stdout_FILE, __stderr_FILE;

#ifdef __64BIT__
/* AIX's FILE (stdio-file.facts: 88 bytes; _cnt 40, _file 44, _flag 52) */
struct __aix_FILE {
	unsigned char *_ptr, *_base, *_bufendp;
	char *__newbase;
	void *_lock;
	int _cnt, _file, __stdioid;
	short _flag, _unused;
	long _unused1[4];
};
_Static_assert(sizeof(struct __aix_FILE) == 88, "AIX FILE size");

#define SLOT_GET(a) ((FILE *)(a)->_unused1[3])   /* the musl stream behind an AIX FILE */
#define SLOT_PUT(a, m) ((a)->_unused1[3] = (long)(m), 0)
#define SLOT_DEL(a) ((a)->_unused1[3] = 0)
struct __aix_FILE _iob[16] = {
	{._file = 0, ._flag = A_IOREAD, ._unused1 = {0, 0, 0, (long)&__stdin_FILE}},
	{._file = 1, ._flag = A_IOWRT, ._unused1 = {0, 0, 0, (long)&__stdout_FILE}},
	{._file = 2, ._flag = A_IOWRT, ._unused1 = {0, 0, 0, (long)&__stderr_FILE}},
};
#else
/* AIX's 32-bit FILE (sysroot/abi/abi32.md "FILE": 32 bytes, measured; the
 * field ORDER differs from 64-bit). No field is unused, so the musl stream
 * behind an AIX FILE lives in a side table instead of an in-FILE slot. The
 * table is populated for _iob at start-up (start() -> __aix_stdio_init,
 * before main) and for heap FILEs by wrap()/fclose. IOMAX bounds the number
 * of simultaneously open AIX FILEs; *(assumed)* sufficient (M5 task 3). */
struct __aix_FILE {
	unsigned char *_ptr;       /* 0 */
	int _cnt;                  /* 4 */
	unsigned char *_base;      /* 8 */
	unsigned char *_bufendp;   /* 12 */
	short _flag;               /* 16 */
	short _file;               /* 18 */
	int __stdioid;             /* 20 */
	char *__newbase;           /* 24 */
	void *_lock;               /* 28 */
};
_Static_assert(sizeof(struct __aix_FILE) == 32, "AIX FILE size (32-bit)");
_Static_assert(__builtin_offsetof(struct __aix_FILE, _cnt) == 4, "_cnt");
_Static_assert(__builtin_offsetof(struct __aix_FILE, _flag) == 16, "_flag");
_Static_assert(__builtin_offsetof(struct __aix_FILE, _file) == 18, "_file");

#define IOMAX 256
static struct __aix_FILE *iom_a[IOMAX];
static FILE *iom_m[IOMAX];
static int iom_n;

static FILE *iom_find(struct __aix_FILE *a)
{
	for (int i = 0; i < iom_n; i++)
		if (iom_a[i] == a)
			return iom_m[i];
	return 0;
}

/* -1 when the table is full: the caller must not hand out an unmapped FILE. */
static int iom_put(struct __aix_FILE *a, FILE *m)
{
	for (int i = 0; i < iom_n; i++)
		if (iom_a[i] == a) {
			iom_m[i] = m;
			return 0;
		}
	if (iom_n >= IOMAX)
		return -1;
	iom_a[iom_n] = a;
	iom_m[iom_n] = m;
	iom_n++;
	return 0;
}

static void iom_del(struct __aix_FILE *a)
{
	for (int i = 0; i < iom_n; i++)
		if (iom_a[i] == a) {
			iom_a[i] = iom_a[--iom_n];
			iom_m[i] = iom_m[iom_n];
			return;
		}
}

#define SLOT_GET(a) iom_find(a)
#define SLOT_PUT(a, m) iom_put(a, m)
#define SLOT_DEL(a) iom_del(a)
struct __aix_FILE _iob[16] = {
	{._file = 0, ._flag = A_IOREAD},
	{._file = 1, ._flag = A_IOWRT},
	{._file = 2, ._flag = A_IOWRT},
};
#endif
/* AIX exports these static buffers for stdin/stdout; programs never need them. */
unsigned char _sibuf[BUFSIZ], _sobuf[BUFSIZ];

#ifdef __64BIT__
hidden void __aix_stdio_init(void) {}
#else
hidden void __aix_stdio_init(void)
{
	iom_put(&_iob[0], &__stdin_FILE);
	iom_put(&_iob[1], &__stdout_FILE);
	iom_put(&_iob[2], &__stderr_FILE);
}
#endif

static FILE *in(FILE *f)
{
	struct __aix_FILE *a = (void *)f;
	if (!a)
		return 0;
	FILE *m = SLOT_GET(a);
	if (a->_flag & A_IOERR)
		m->flags |= F_ERR;   /* set by the program (e.g. gnulib fseterr) */
	return m;
}

static void out(FILE *f)
{
	struct __aix_FILE *a = (void *)f;
	FILE *m = SLOT_GET(a);
	if (!m)
		return;
	a->_cnt = 0;
	a->_file = m->fd;
	a->_flag = (a->_flag & ~(A_IOEOF | A_IOERR)) | (m->flags & F_EOF ? A_IOEOF : 0) |
		   (m->flags & F_ERR ? A_IOERR : 0);
}

static FILE *wrap(FILE *m, const char *mode)
{
	if (!m)
		return 0;
	struct __aix_FILE *a = calloc(1, sizeof *a);
	if (!a) {
		__m_fclose(m);
		errno = ENOMEM;
		return 0;
	}
	if (SLOT_PUT(a, m)) {
		free(a);
		__m_fclose(m);
		errno = EMFILE; /* FOPEN_MAX-style limit: IOMAX open AIX FILEs */
		return 0;
	}
	a->_flag = mode && (mode[0] == 'r' ? !strchr(mode, '+') : 0) ? A_IOREAD
		   : mode && strchr(mode, '+') ? A_IORW : A_IOWRT;
	out((FILE *)a);
	return (FILE *)a;
}

static void unwrap(FILE *f)
{
	struct __aix_FILE *a = (void *)f;
	SLOT_DEL(a);
	if (a < _iob || a >= _iob + 16)
		free(a);
	else
		*a = (struct __aix_FILE){0};
}

#define F(ret, name, params, args) \
	ret name params { FILE *m = in(f); ret r = __m_##name args; out(f); return r; }
#define V(name, params, args) \
	void name params { FILE *m = in(f); __m_##name args; out(f); }
#define O(name, params, args) \
	FILE *name params { return wrap(__m_##name args, 0); }
#define R(name)
/* fclose and pclose free the AIX FILE, so are defined separately. At 32-bit,
 * fgetwc/getwc also get a hand-written WEOF fix below, so keep the generated
 * ones under unused names. */
#define fclose fclose_unused
#define pclose pclose_unused
#if !defined(__64BIT__)
#define fgetwc fgetwc_unused
#define getwc getwc_unused
#endif
#include "stdio.list.h"
#undef fclose
#undef pclose
#if !defined(__64BIT__)
#undef fgetwc
#undef getwc
#endif

int fclose(FILE *f)
{
	int r = __m_fclose(in(f));
	unwrap(f);
	return r;
}

int pclose(FILE *f)
{
	int r = __m_pclose(in(f));
	unwrap(f);
	return r;
}

#if !defined(__64BIT__)
/* Wide-stdio EOF fix (32-bit only). Musl 1.2.6 stores the internal wide-read
 * result in a wchar_t; the measured 32-bit wchar_t is 16 bits, so its WEOF
 * (-1) reaches the public fgetwc as 0xffff instead of -1. IBM's 32-bit cat
 * uses this path and never sees EOF. Restore AIX's 32-bit wint_t WEOF here;
 * the 64-bit path keeps the generated wrapper above (its wchar_t is wide
 * enough for WEOF). */
wint_t fgetwc(FILE *f)
{
	FILE *m = in(f);
	wint_t r = __m_fgetwc(m);
	if (r == (wint_t)(wchar_t)WEOF)
		r = WEOF;
	out(f);
	return r;
}

wint_t getwc(FILE *f)
{
	return fgetwc(f);
}
#endif

FILE *fopen64(const char *p, const char *mo) { return wrap(__m_fopen(p, mo), mo); }

FILE *freopen(const char *p, const char *mo, FILE *f)
{
	FILE *m = __m_freopen(p, mo, in(f));
	if (!m) {
		unwrap(f);
		return 0;
	}
	SLOT_PUT((struct __aix_FILE *)f, m);
	out(f);
	return f;
}

FILE *freopen64(const char *p, const char *mo, FILE *f) { return freopen(p, mo, f); }

int fprintf(FILE *f, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int r = vfprintf(f, fmt, ap);
	va_end(ap);
	return r;
}

int fscanf(FILE *f, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int r = vfscanf(f, fmt, ap);
	va_end(ap);
	return r;
}

int fwprintf(FILE *f, const wchar_t *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int r = vfwprintf(f, fmt, ap);
	va_end(ap);
	return r;
}

int fwscanf(FILE *f, const wchar_t *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int r = vfwscanf(f, fmt, ap);
	va_end(ap);
	return r;
}

size_t __fpending(FILE *f) { return __m___fpending(in(f)); }
int __fsetlocking(FILE *f, int t) { return __m___fsetlocking(in(f), t); }
int __fpurge(FILE *f) { int r = __m___fpurge(in(f)); out(f); return r; }
int fpurge(FILE *f) { return __fpurge(f); }

/* Large-file names: off_t is 64-bit already. */
int fseeko64(FILE *f, off_t o, int w) { return fseeko(f, o, w); }
off_t ftello64(FILE *f) { return ftello(f); }
int fgetpos64(FILE *f, fpos_t *p) { return fgetpos(f, p); }
int fsetpos64(FILE *f, const fpos_t *p) { return fsetpos(f, p); }
FILE *tmpfile64(void) { return tmpfile(); }

/* The out-of-line halves of AIX's getc/putc macros. */
int __filbuf(FILE *f)
{
	struct __aix_FILE *a = (void *)f;
	FILE *m = in(f);
	a->_flag |= A_IOREAD;
	int r = __m_getc_unlocked(m);
	out(f);
	return r;
}

int __flsbuf(int c, FILE *f)
{
	struct __aix_FILE *a = (void *)f;
	FILE *m = in(f);
	a->_flag |= A_IOWRT;
	int r = __m_putc_unlocked(c, m);
	out(f);
	return r;
}

weak_alias(__filbuf, _filbuf);
weak_alias(__flsbuf, _flsbuf);

/* _findiop: a free AIX FILE (old interface; streams are allocated now). */
FILE *_findiop(void)
{
	return calloc(1, sizeof(struct __aix_FILE));
}

/* _cleanup: flush all streams (called by old exit paths). */
void _cleanup(void)
{
	__m_fflush(0);
}
