/* M5 task 5 (32-bit) execution gate: a kit-built 32-bit EQUIVALENT of AIX's
 * /usr/bin/cat, run under aixemu32 (qemu-ppc Book-A + the 32-bit loader).
 *
 * Exercises the copy path a real cat uses -- open, fstat (it sizes the read
 * against the file), read, write, close -- and so the 32-bit stat layout and
 * the read/write kernel calls end to end. See tools32_echo.c for why this is
 * an equivalent rather than IBM's binary.
 *
 * Usage: tools32_cat FILE...   Expected: each file's bytes copied to stdout. */
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	if (argc < 2)
		return 0;
	for (int i = 1; i < argc; i++) {
		int fd = open(argv[i], 0);
		if (fd < 0)
			return 1;
		struct stat st;
		if (fstat(fd, &st) != 0)
			return 1;
		/* A real cat sizes its buffer against the file; clamp it so a
		 * huge file does not allocate more than the chunk. */
		unsigned long cap = 65536;
		if (st.st_size > 0 && st.st_size < (long)cap)
			cap = (unsigned long)st.st_size;
		char buf[65536];
		ssize_t n;
		while ((n = read(fd, buf, cap)) > 0)
			if (write(1, buf, n) != n)
				return 1;
		close(fd);
	}
	return 0;
}