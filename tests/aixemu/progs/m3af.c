/* m3af: the AF* attribute-file API — wave 2c (missing-exports plan, Task 3).
 *
 * Purpose: the four JFS2 helpers (chfs64/defragfs/fsck64/logredo64) import
 * AFopen/AFclose/AFgetatr/AFnxtrec/_AF_rmutex from libc.a(shr_64.o)
 * (usage analysis §2 #4-8; AFgetrec/AFrewind complete the IN/AFdefs.h
 * family), and libwlm uses the family too. The API is a record-file
 * reader: AFopen opens the file, AFnxtrec iterates the records, AFgetatr
 * fetches an attribute by name from a record, AFgetrec finds a record by
 * attribute name, AFrewind restarts, AFclose shuts down.
 *
 * The record format is the *(assumed)* one documented in
 * libc/src/aix/attrfile.c (records = lines; '*' comments; whitespace-
 * separated name=value tokens with C escapes). This probe exercises the
 * API mechanics against a fixture it writes itself — the real JFS2/WLM
 * behaviour verification is deferred to the VM/IBM-command work per the
 * plan.
 *
 * Checks:
 * - AFopen on a fixture -> handle; on a missing file -> NULL.
 * - AFnxtrec iterates the records (comment and blank lines skipped);
 *   AFgetatr fetches values by name, NULL for unknown names; escapes in
 *   values are processed; a token without '=' is a name with an empty
 *   value.
 * - AFnxtrec returns NULL past the last record; AFrewind restarts the
 *   iteration.
 * - AFgetrec finds the record carrying an attribute name.
 * - AFclose returns 0; the error-convention branches (AFopen with
 *   maxrecsiz=0, AFclose(NULL), AFrewind(NULL) -> NULL/EINVAL paths);
 *   _AF_rmutex is exported RW data (address taken, first word zero,
 *   word[1] = the documented AIX mutex init flag).
 *
 * Build and run (link the archive directly, as for the m3wave1 probe):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/m3af.c \
 *       -o /tmp/m3af build/libc/libc.a
 *   AIXEMU_LIB=build/libc timeout 30 aixemu/aixemu /tmp/m3af
 * RED before attrfile.c: the -nostdlib link fails — the sysroot's
 * link-only stub libc.a masks the gap under the default link, so add
 * -nostdlib:
 *   build/aixkit/bin/aix-cc -O1 -nostdlib tests/aixemu/progs/m3af.c \
 *       build/sysroot/usr/lib/crt0_64.o build/libc/libc.a \
 *       build/sysroot/usr/lib/libgcc.a -o /tmp/m3af
 *   -> undefined reference to `.AFopen' and the other six names
 * and the stub-linked binary fails to load under AIXEMU_LIB=build/libc:
 *   "AFopen not exported by libc.a(shr_64.o)".
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>

/* Hand-declared per IN/AFdefs.h (AIX 7.2, private reference; the open
 * sysroot headers do not carry the family). */
struct ATTR {
	char *AT_name;
	char *AT_value;
};
struct AFILE {
	FILE *AF_iop;
	int AF_rsiz;
	int AF_natr;
	char *AF_cbuf;
	char *AF_dbuf;
	struct ATTR *AF_catr;
	struct ATTR *AF_datr;
};
typedef struct AFILE *AFILE_t;

AFILE_t AFopen(char *filename, int maxrecsiz, int maxnumatr);
int AFclose(AFILE_t af);
int AFrewind(AFILE_t af);
struct ATTR *AFnxtrec(AFILE_t af);
struct ATTR *AFgetrec(AFILE_t af, char *name);
char *AFgetatr(struct ATTR *at, char *name);
extern long _AF_rmutex[8];    /* RW data (AIX export class) */

static int fails;
static void chk(int ok, const char *what)
{
	if (!ok) {
		printf("FAIL %s\n", what);
		fails++;
	}
}

#define FIXTURE "/tmp/m3af.fixture"

static void write_fixture(void)
{
	FILE *f = fopen(FIXTURE, "w");
	if (!f) {
		printf("FAIL fixture not writable\n");
		return;
	}
	fputs("* a comment line\n", f);
	fputs("alpha=1 beta=2\n", f);
	fputs("\n", f);                       /* blank line: skipped */
	fputs("   gamma=3\n", f);             /* leading spaces: skipped */
	fputs("esc=a\\tb bare\n", f);         /* escape + bare token */
	fputs("empty=\n", f);                 /* name with an empty value */
	fclose(f);
}

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);

	write_fixture();

	/* ---- open ---- */
	AFILE_t af = AFopen(FIXTURE, 256, 8);
	chk(af != 0, "AFopen gives a handle");
	chk(AFopen("/tmp/m3af-no-such-file", 256, 8) == 0, "AFopen(missing) == NULL");
	if (!af) {
		printf("FAIL m3af (%d)\n", fails + 1);
		return 1;
	}

	/* ---- iteration: record 1 (alpha, beta) ---- */
	struct ATTR *rec = AFnxtrec(af);
	chk(rec != 0, "first record");
	chk(rec && AFgetatr(rec, "alpha") && !strcmp(AFgetatr(rec, "alpha"), "1"),
	    "AFgetatr alpha=1");
	chk(rec && AFgetatr(rec, "beta") && !strcmp(AFgetatr(rec, "beta"), "2"),
	    "AFgetatr beta=2");
	chk(rec && AFgetatr(rec, "nope") == 0, "AFgetatr unknown name == NULL");

	/* ---- record 2 (gamma; the blank line was skipped) ---- */
	rec = AFnxtrec(af);
	chk(rec && AFgetatr(rec, "gamma") && !strcmp(AFgetatr(rec, "gamma"), "3"),
	    "second record gamma=3");

	/* ---- record 3: escapes processed, bare token = empty value ---- */
	rec = AFnxtrec(af);
	chk(rec && AFgetatr(rec, "esc") && !strcmp(AFgetatr(rec, "esc"), "a\tb"),
	    "escape \\t processed in the value");
	chk(rec && AFgetatr(rec, "bare") && !strcmp(AFgetatr(rec, "bare"), ""),
	    "token without '=' is a name with an empty value");

	/* ---- record 4: empty= (empty value) ---- */
	rec = AFnxtrec(af);
	chk(rec && AFgetatr(rec, "empty") && !strcmp(AFgetatr(rec, "empty"), ""),
	    "name= with an empty value");

	/* ---- past the last record ---- */
	chk(AFnxtrec(af) == 0, "AFnxtrec == NULL past EOF");

	/* ---- rewind restarts the iteration ---- */
	chk(AFrewind(af) == 0, "AFrewind");
	rec = AFnxtrec(af);
	chk(rec && AFgetatr(rec, "alpha") && !strcmp(AFgetatr(rec, "alpha"), "1"),
	    "iteration restarts after AFrewind");

	/* ---- AFgetrec finds the record carrying a name ---- */
	rec = AFgetrec(af, "gamma");
	chk(rec && AFgetatr(rec, "gamma") && !strcmp(AFgetatr(rec, "gamma"), "3"),
	    "AFgetrec finds the gamma record");
	chk(AFgetrec(af, "nope") == 0, "AFgetrec unknown name == NULL");

	/* ---- close ---- */
	chk(AFclose(af) == 0, "AFclose == 0");

	/* ---- error conventions (attrfile.c's implemented branches) ---- */
	errno = 0;
	chk(AFopen(FIXTURE, 0, 8) == 0 && errno == EINVAL,
	    "AFopen(maxrecsiz=0) == NULL/EINVAL");
	errno = 0;
	chk(AFopen(FIXTURE, 1, 8) == 0 && errno == EINVAL,
	    "AFopen(maxrecsiz=1) == NULL/EINVAL (no room for a character)");
	errno = 0;
	chk(AFclose(0) == EOF && errno == EINVAL, "AFclose(NULL) == EOF/EINVAL");
	errno = 0;
	chk(AFrewind(0) == EOF && errno == EINVAL, "AFrewind(NULL) == EOF/EINVAL");

	/* ---- _AF_rmutex: exported RW data. The address check is the
	 * runtime proof the import resolved: an unresolved data import
	 * lands as zero. Word[1]=2 is the documented AIX mutex static
	 * initialiser flag attrfile.c defines it with. ---- */
	void *rm = (void *)_AF_rmutex;
	chk(rm != 0 && _AF_rmutex[0] == 0 && _AF_rmutex[1] == 2,
	    "_AF_rmutex exported, zeroed, init flag set");

	if (fails) {
		printf("FAIL m3af (%d)\n", fails);
		return 1;
	}
	printf("OK m3af\n");
	return 0;
}
