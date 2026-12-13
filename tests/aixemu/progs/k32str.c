/* M5 task 5 (pieces 3 + 4) probe: the 32-bit libc must export the FULL plain
 * string-name set that the 64-bit side provides, so a guest importing any of
 * them links against libc.a(shr.o).
 *
 * The set (the 64-bit reference = shr_64.o plain exports + string_64.o):
 *   piece 3: strcmp strcpy memcpy strcat
 *   piece 4: memmove strncpy strncat bcopy
 * (The rest of the plain family -- strlen/memset/memcmp/strstr/strchr/... --
 * AIX's shr.o already exports, so they were never broken.)
 *
 * Why this needs its own probe:
 * AIX's own libc.a(shr.o) reaches these only as kernel millicode XO imports
 * (___strcmp 0xdc00, ___strcpy 0xfc00, ___memcpy/___memmove 0xf000); IBM
 * compilers inline them via <string.h> builtins, so AIX never exports the
 * plain names. But clang's powerpc-ibm-aix target emits a plain .X call for
 * an explicit use, and the loader matches a ".X" reference against a plain
 * "X" export. The open 32-bit shr.o defined only musl's dotted .X forms in
 * its export surface, so a 32-bit guest calling the plain names FAILED TO
 * LINK (measured, pieces 3 and 4). The fix exports the plain names from
 * shr.o (sysroot/libs/libc.a/shr.o.exports); musl's objects already define
 * them inside shr.o, so no separate string member is needed.
 *
 * Built -fno-builtin: at the default codegen level clang inlines
 * strcpy/strcat, lowers memcpy/memmove/bcopy to the ___memmove millicode,
 * and (measured, piece 3) leaves .strncpy/.strncat as real external
 * references. -fno-builtin forces a real external .X reference for EVERY
 * name below (verified: all eight appear as U symbols), which is exactly
 * what the shr.o export surface must satisfy. The default-flag path is
 * covered separately by the k32strdf build in exec32.sh.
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

	/* --- piece 3: strcmp/strcpy/memcpy/strcat --- */
	/* Each call becomes a real external reference under -fno-builtin. */
	strcpy(dst, "abc");          /* dst = "abc"           */
	strcat(dst, "def");          /* dst = "abcdef"        */
	memcpy(dst + 3, "XYZ", 3);   /* dst = "abcXYZ"        */

	int eq  = strcmp(dst, "abcXYZ");   /* 0: identical           */
	int neg = strcmp("abc", "abd");    /* 'c'-'d' < 0            */
	int pos = strcmp("abd", "abc");    /* 'd'-'c' > 0            */
	int ne  = strcmp(dst, "abcXYZW");  /* dst shorter: nonzero   */

	int p3_bytes = (dst[0] == 'a' && dst[3] == 'X' &&
			dst[5] == 'Z' && dst[6] == '\0');

	printf("OBS p3 strcmp eq=%d neg=%d pos=%d ne=%d\n", eq, neg, pos, ne);
	printf("OBS p3 strcpy/strcat/memcpy -> [%s] bytes_ok=%d\n", dst, p3_bytes);

	/* --- piece 4: memmove/strncpy/strncat/bcopy --- */

	/* memmove: overlapping copy (must behave as if via a temp buffer).
	 * o = "abcdef\0"; move all 7 bytes two places right -> "ababcdef\0". */
	char o[16] = "abcdef";
	memmove(o + 2, o, 7);
	int p4_memmove = (o[0] == 'a' && o[1] == 'b' && o[2] == 'a' &&
			  o[3] == 'b' && o[4] == 'c' && o[5] == 'd' &&
			  o[6] == 'e' && o[7] == 'f' && o[8] == '\0');

	/* strncpy, short source: "abc" into 6 bytes -> "abc" + NUL padding. */
	char n1[8];
	strncpy(n1, "abc", 6);
	int p4_strncpy_pad = (n1[0] == 'a' && n1[1] == 'b' && n1[2] == 'c' &&
			      n1[3] == '\0' && n1[4] == '\0' && n1[5] == '\0');

	/* strncpy, long source: first 4 bytes only, NO NUL terminator. */
	char n2[8];
	strncpy(n2, "abcdefgh", 4);
	int p4_strncpy_trunc = (n2[0] == 'a' && n2[1] == 'b' &&
				n2[2] == 'c' && n2[3] == 'd');

	/* strncat: append at most 3 chars + NUL: "ab" + "cde" -> "abcde". */
	char c[16] = "ab";
	strncat(c, "cdefgh", 3);
	int p4_strncat = (c[0] == 'a' && c[1] == 'b' && c[2] == 'c' &&
			  c[3] == 'd' && c[4] == 'e' && c[5] == '\0');

	/* bcopy: "wxyz\0" (5 bytes) into b. */
	char b[16];
	bcopy("wxyz", b, 5);
	int p4_bcopy = (b[0] == 'w' && b[1] == 'x' && b[2] == 'y' &&
			b[3] == 'z' && b[4] == '\0');

	printf("OBS p4 memmove -> [%s] ok=%d\n", o, p4_memmove);
	printf("OBS p4 strncpy pad=%d trunc=%d\n", p4_strncpy_pad, p4_strncpy_trunc);
	printf("OBS p4 strncat -> [%s] ok=%d\n", c, p4_strncat);
	printf("OBS p4 bcopy -> [%s] ok=%d\n", b, p4_bcopy);

	int ok = (eq == 0) && (neg < 0) && (pos > 0) && (ne != 0) && p3_bytes &&
		 p4_memmove && p4_strncpy_pad && p4_strncpy_trunc &&
		 p4_strncat && p4_bcopy;
	printf("k32str: %s\n", ok ? "done" : "FAIL");
	return ok ? 0 : 1;
}