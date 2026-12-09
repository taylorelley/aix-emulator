/* M5 task 5 (32-bit) execution gate: a kit-built 32-bit EQUIVALENT of AIX's
 * /usr/bin/head, run under aixemu32 (qemu-ppc Book-A + the 32-bit loader).
 *
 * Exercises the read path a real head uses -- open, fstat (the size it reads
 * against), read, close -- plus the line counting. See tools32_echo.c for why
 * this is an equivalent rather than IBM's binary.
 *
 * Usage: tools32_head [-n LINES] FILE...   Expected: the first LINES lines of
 * each file (default 10), AIX head semantics. */
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

/* The plain string names are now in the open 32-bit libc's export surface (M5
 * task 5 pieces 3+4); this probe still uses only strlen because it needs
 * nothing more, not because the rest are missing. */
extern unsigned long strlen(const char *);

static void outs(const char *s)
{
	unsigned long n = strlen(s);
	if (n && write(1, s, n) != (long)n)
		_exit(1);
}

int main(int argc, char **argv)
{
	long want = 10;
	int i = 1;
	if (argc > 2 && argv[1][0] == '-' && argv[1][1] == 'n') {
		long v = 0;
		const char *p = argv[2];
		if (!*p)
			return 1;
		for (; *p; p++) {	/* digits only */
			if (*p < '0' || *p > '9')
				return 1;
			v = v * 10 + (*p - '0');
		}
		want = v;
		i = 3;
	}
	for (; i < argc; i++) {
		int fd = open(argv[i], 0);
		if (fd < 0)
			return 1;
		struct stat st;
		if (fstat(fd, &st) != 0)	/* the size a real head reads against */
			return 1;
		char buf[4096];
		long lines = 0;
		int done = 0;
		ssize_t n;
		while (!done && (n = read(fd, buf, sizeof buf)) > 0) {
			ssize_t cut = n;	/* bytes of this chunk to emit */
			for (ssize_t j = 0; j < n; j++)
				if (buf[j] == '\n' && ++lines >= want) {
					cut = j + 1;
					done = 1;
					break;
				}
			if (write(1, buf, cut) != cut)
				return 1;
		}
		close(fd);
	}
	return 0;
}