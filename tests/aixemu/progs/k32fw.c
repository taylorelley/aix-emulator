/* k32fw.c — 32-bit wide-stdio EOF regression probe.
 *
 * IBM's 32-bit cat uses the wide stdio path (getwc/putwchar). Musl 1.2.6
 * stores the internal wide-read result in a wchar_t; at 32-bit wchar_t is 16
 * bits, so its WEOF (-1) can reach the public fgetwc as 0xffff instead of
 * -1. This probe copies a file with fgetwc/putwchar and requires the real
 * WEOF. The iteration bound turns the old failure into a quick exit instead
 * of an endless loop.
 *
 * Build/run (VM): build with the open kit, stage the open libc.a, then run
 * with LIBPATH pointing at it. Expected once fixed: the file bytes on stdout,
 * "k32fw: done" on stderr, and exit 0.
 */
#include <locale.h>
#include <stdio.h>
#include <wchar.h>

int main(int argc, char **argv)
{
	FILE *f;
	wint_t c;
	int n = 0;

	if (argc != 2)
		return 2;
	setlocale(LC_ALL, "");
	f = fopen(argv[1], "r");
	if (!f)
		return 3;
	for (;;) {
		c = fgetwc(f);
		if (c == WEOF)
			break;
		if (++n > 1000)
			return 4;
		if (putwchar(c) == WEOF)
			return 5;
	}
	if (fclose(f) != 0)
		return 6;
	fprintf(stderr, "k32fw: n=%d\n", n);
	fputs("k32fw: done\n", stderr);
	return n > 0 ? 0 : 7;
}