/* M5 task 5 (piece 3) probe: the 32-bit libc must export the PLAIN string
 * names strcmp/strcpy/memcpy/strcat that a guest importing them links against.
 *
 * Why this needs its own probe (M5 task 5 piece 3, report finding #2):
 * AIX's own libc.a(shr.o) reaches these four only as kernel millicode XO
 * imports (___strcmp 0xdc00, ___strcpy 0xfc00, ___memcpy/___memmove 0xf000);
 * IBM compilers inline them via <string.h> builtins, so AIX never exports the
 * plain names. But clang's powerpc-ibm-aix target emits a plain .strcmp/.strcpy/
 * .memcpy/.strcat call for an explicit use, and the loader matches a ".X"
 * reference against a plain "X" export. The open 32-bit shr.o defined only the
 * dotted .X forms (musl), so a 32-bit guest calling the plain names FAILED TO
 * LINK (measured: strcmp/strcpy/memcpy/strcat unresolved; strlen/memset/...
 * fine, because AIX *does* export those plain names). The fix exports the four
 * plain names from shr.o (sysroot/libs/libc.a/shr.o.exports); musl's objects
 * already define them, so no separate string member is needed.
 *
 * Built -fno-builtin: at the default codegen level clang inlines strcpy/strcat
 * and lowers memcpy to the ___memmove millicode, so those would not exercise
 * the plain-name exports. -fno-builtin forces a real external .strcpy/.strcat/
 * .memcpy/.strcmp reference for each (verified: all four appear as U symbols),
 * which is exactly what the shr.o export surface must satisfy.
 *
 * Build (32-bit, kit): aix-cc -maix32 -O1 -fno-builtin k32str.c -o k32str -lc
 * Run:   ./k32str   (under aixemu32). Expected: "k32str: done", exit 0.
 */
#include <stdio.h>
#include <string.h>

static char dst[32];

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);

	/* Each call becomes a real external reference under -fno-builtin. */
	strcpy(dst, "abc");          /* dst = "abc"           */
	strcat(dst, "def");          /* dst = "abcdef"        */
	memcpy(dst + 3, "XYZ", 3);   /* dst = "abcXYZ"        */

	/* strcmp: equal (0), a known negative/positive pair, a non-equal pair. */
	int eq  = strcmp(dst, "abcXYZ");   /* 0: identical           */
	int neg = strcmp("abc", "abd");    /* 'c'-'d' < 0            */
	int pos = strcmp("abd", "abc");    /* 'd'-'c' > 0            */
	int ne  = strcmp(dst, "abcXYZW");  /* dst shorter: nonzero   */

	/* Byte-for-byte verification of strcpy + strcat + memcpy. */
	int bytes_ok = (dst[0] == 'a' && dst[3] == 'X' &&
			dst[5] == 'Z' && dst[6] == '\0');

	printf("OBS strcmp eq=%d neg=%d pos=%d ne=%d\n", eq, neg, pos, ne);
	printf("OBS strcpy/strcat/memcpy -> [%s] bytes_ok=%d\n", dst, bytes_ok);

	int ok = (eq == 0) && (neg < 0) && (pos > 0) && (ne != 0) && bytes_ok;
	printf("k32str: %s\n", ok ? "done" : "FAIL");
	return ok ? 0 : 1;
}