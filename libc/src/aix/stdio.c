/* aixlibc: AIX's FILE, mapped onto musl streams.
 *
 * AIX programs use the 88-byte FILE of AIX's <stdio.h> (sysroot/abi/
 * stdio-file.facts): stdin/stdout/stderr are &_iob[0..2], and the getc/putc
 * macros compiled into programs work on _ptr/_cnt/_flag directly, calling
 * __filbuf/__flsbuf when _cnt runs out. Each AIX FILE here fronts a musl
 * stream (kept in a slot AIX leaves unused) and keeps _cnt at 0, so every
 * macro getc/putc reaches __filbuf/__flsbuf; _flag carries the EOF and error
 * bits and _file the descriptor. Compiled without the __m_ renames
 * (AIXLIBC_STDIO_C), so `fputc` here is the exported wrapper and `__m_fputc`
 * musl's function. */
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
size_t __m___fpending(FILE *);
int __m___fsetlocking(FILE *, int);
int __m___fpurge(FILE *);

extern FILE __stdin_FILE, __stdout_FILE, __stderr_FILE;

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

#define SLOT(a) ((a)->_unused1[3])   /* the musl stream behind an AIX FILE */
struct __aix_FILE _iob[16] = {
	{._file = 0, ._flag = A_IOREAD, ._unused1 = {0, 0, 0, (long)&__stdin_FILE}},
	{._file = 1, ._flag = A_IOWRT, ._unused1 = {0, 0, 0, (long)&__stdout_FILE}},
	{._file = 2, ._flag = A_IOWRT, ._unused1 = {0, 0, 0, (long)&__stderr_FILE}},
};
/* AIX exports these static buffers for stdin/stdout; programs never need them. */
unsigned char _sibuf[BUFSIZ], _sobuf[BUFSIZ];

hidden void __aix_stdio_init(void) {}

static FILE *in(FILE *f)
{
	struct __aix_FILE *a = (void *)f;
	if (!a)
		return 0;
	FILE *m = (FILE *)SLOT(a);
	if (a->_flag & A_IOERR)
		m->flags |= F_ERR;   /* set by the program (e.g. gnulib fseterr) */
	return m;
}

static void out(FILE *f)
{
	struct __aix_FILE *a = (void *)f;
	FILE *m = (FILE *)SLOT(a);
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
	SLOT(a) = (long)m;
	a->_flag = mode && (mode[0] == 'r' ? !strchr(mode, '+') : 0) ? A_IOREAD
		   : mode && strchr(mode, '+') ? A_IORW : A_IOWRT;
	out((FILE *)a);
	return (FILE *)a;
}

static void unwrap(FILE *f)
{
	struct __aix_FILE *a = (void *)f;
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
/* fclose and pclose free the AIX FILE, so are defined separately. */
#define fclose fclose_unused
#define pclose pclose_unused
#include "stdio.list.h"
#undef fclose
#undef pclose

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

FILE *fopen64(const char *p, const char *mo) { return wrap(__m_fopen(p, mo), mo); }

FILE *freopen(const char *p, const char *mo, FILE *f)
{
	FILE *m = __m_freopen(p, mo, in(f));
	if (!m) {
		unwrap(f);
		return 0;
	}
	SLOT((struct __aix_FILE *)f) = (long)m;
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
