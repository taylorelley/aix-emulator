/* aixemu: minimal freestanding runtime (string functions, formatted output,
 * allocation, file reading) on raw Linux syscalls. */
#include "sys.h"

char **host_environ;

void *memcpy(void *d, const void *s, size_t n)
{
	u8 *a = d;
	const u8 *b = s;
	while (n--)
		*a++ = *b++;
	return d;
}

void *memmove(void *d, const void *s, size_t n)
{
	u8 *a = d;
	const u8 *b = s;
	if (a < b || a >= b + n)
		return memcpy(d, s, n);
	while (n--)
		a[n] = b[n];
	return d;
}

void *memset(void *d, int c, size_t n)
{
	u8 *a = d;
	while (n--)
		*a++ = (u8)c;
	return d;
}

int memcmp(const void *x, const void *y, size_t n)
{
	const u8 *a = x, *b = y;
	for (; n; n--, a++, b++)
		if (*a != *b)
			return *a - *b;
	return 0;
}

size_t strlen(const char *s)
{
	size_t n = 0;
	while (s[n])
		n++;
	return n;
}

int strcmp(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return (u8)*a - (u8)*b;
}

int strncmp(const char *a, const char *b, size_t n)
{
	for (; n; n--, a++, b++) {
		if (*a != *b)
			return (u8)*a - (u8)*b;
		if (!*a)
			return 0;
	}
	return 0;
}

char *strchr(const char *s, int c)
{
	for (;; s++) {
		if (*s == (char)c)
			return (char *)s;
		if (!*s)
			return NULL;
	}
}

char *strrchr(const char *s, int c)
{
	const char *r = NULL;
	for (;; s++) {
		if (*s == (char)c)
			r = s;
		if (!*s)
			return (char *)r;
	}
}

char *getenv_host(const char *name)
{
	size_t n = strlen(name);
	for (char **e = host_environ; e && *e; e++)
		if (!strncmp(*e, name, n) && (*e)[n] == '=')
			return *e + n + 1;
	return NULL;
}

/* ---- formatted output: %s %c %d %u %x %p with l/ll and width/0 flags ---- */
struct out {
	char *buf;
	size_t n, len;
};

static void put(struct out *o, char c)
{
	if (o->len + 1 < o->n)
		o->buf[o->len] = c;
	o->len++;
}

static void vfmt(struct out *o, const char *f, __builtin_va_list ap)
{
	for (; *f; f++) {
		if (*f != '%') {
			put(o, *f);
			continue;
		}
		f++;
		int zero = 0, width = 0, lng = 0;
		if (*f == '0')
			zero = 1, f++;
		while (*f >= '0' && *f <= '9')
			width = width * 10 + (*f++ - '0');
		while (*f == 'l')
			lng = 1, f++;
		char tmp[32];
		int t = 0;
		if (*f == 's') {
			const char *s = __builtin_va_arg(ap, const char *);
			if (!s)
				s = "(null)";
			size_t l = strlen(s);
			for (; width > (int)l; width--)
				put(o, ' ');
			while (*s)
				put(o, *s++);
			continue;
		}
		if (*f == 'c') {
			put(o, (char)__builtin_va_arg(ap, int));
			continue;
		}
		if (*f == '%') {
			put(o, '%');
			continue;
		}
		u64 v;
		int neg = 0, base = 10;
		if (*f == 'p') {
			v = (u64)__builtin_va_arg(ap, void *);
			base = 16;
			put(o, '0');
			put(o, 'x');
		} else if (*f == 'd') {
			i64 s = lng ? __builtin_va_arg(ap, long) : __builtin_va_arg(ap, int);
			if (s < 0)
				neg = 1, v = -(u64)s;
			else
				v = s;
		} else {
			v = lng ? __builtin_va_arg(ap, unsigned long) : __builtin_va_arg(ap, unsigned int);
			if (*f == 'x')
				base = 16;
		}
		do {
			tmp[t++] = "0123456789abcdef"[v % base];
			v /= base;
		} while (v);
		if (neg)
			tmp[t++] = '-';
		for (; width > t; width--)
			put(o, zero ? '0' : ' ');
		while (t)
			put(o, tmp[--t]);
	}
}

int snprintf_s(char *buf, size_t n, const char *f, ...)
{
	struct out o = {buf, n, 0};
	__builtin_va_list ap;
	__builtin_va_start(ap, f);
	vfmt(&o, f, ap);
	__builtin_va_end(ap);
	if (n)
		buf[o.len < n ? o.len : n - 1] = 0;
	return (int)o.len;
}

void eprintf(const char *f, ...)
{
	char buf[1024];
	struct out o = {buf, sizeof buf, 0};
	__builtin_va_list ap;
	__builtin_va_start(ap, f);
	vfmt(&o, f, ap);
	__builtin_va_end(ap);
	lsys3(SYS_write, 2, buf, o.len < sizeof buf ? o.len : sizeof buf - 1);
}

_Noreturn void die(const char *f, ...)
{
	char buf[1024];
	struct out o = {buf, sizeof buf, 0};
	__builtin_va_list ap;
	__builtin_va_start(ap, f);
	vfmt(&o, f, ap);
	__builtin_va_end(ap);
	lsys3(SYS_write, 2, "aixemu: ", 8);
	lsys3(SYS_write, 2, buf, o.len < sizeof buf ? o.len : sizeof buf - 1);
	lsys3(SYS_write, 2, "\n", 1);
	lsys1(SYS_exit_group, 127);
	__builtin_unreachable();
}

void *map_anon(u64 addr, u64 size, int prot)
{
	long r = lsys6(SYS_mmap, addr, size, prot, MAP_PRIVATE | MAP_ANONYMOUS | (addr ? MAP_FIXED : 0), -1, 0);
	if (r < 0 && r > -4096)
		die("mmap(%lx, %lx) failed: %ld", addr, size, -r);
	return (void *)r;
}

/* Bump allocator for the loader's own bookkeeping (never freed). */
void *xalloc(size_t n)
{
	static u8 *cur, *end;
	n = (n + 15) & ~15UL;
	if (cur + n > end) {
		size_t chunk = n > (1 << 20) ? n : (1 << 20);
		cur = map_anon(0, chunk, PROT_READ | PROT_WRITE);
		end = cur + chunk;
	}
	void *p = cur;
	cur += n;
	return p;
}

u8 *read_file(const char *path, u64 *size)
{
	long fd = lsys4(SYS_openat, AT_FDCWD, path, 0, 0);
	if (fd < 0)
		return NULL;
	long end = lsys3(SYS_lseek, fd, 0, 2);
	lsys3(SYS_lseek, fd, 0, 0);
	u8 *buf = map_anon(0, end + 1, PROT_READ | PROT_WRITE);
	long got = 0;
	while (got < end) {
		long r = lsys3(SYS_read, fd, buf + got, end - got);
		if (r <= 0)
			die("read %s failed", path);
		got += r;
	}
	lsys1(SYS_close, fd);
	*size = end;
	return buf;
}
