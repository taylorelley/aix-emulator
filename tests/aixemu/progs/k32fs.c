/* M5 task 5 (32-bit) execution probe: the stat and directory kernel calls a
 * tool-like program makes -- stat/fstat/lstat/fstatat and readdir -- served by
 * the loader's kernel emulation (aixemu/fs.c).
 *
 * Runs UNCHANGED as 32-bit or 64-bit. The two widths have DIFFERENT AIX
 * layouts, and the loader must fill each one correctly:
 *   - struct stat: 116 bytes at 32-bit with a 4-byte st_size at +28; 176 bytes
 *     at 64-bit with an int st_ssize at +40 and an 8-byte st_size at +168
 *     (sysroot/abi/abi32/stat.facts, sysroot/abi/stat.facts).
 *   - struct dirent: {unsigned long d_offset, ino_t d_ino, unsigned short
 *     d_reclen, d_namlen, char d_name[]} -- 12-byte header at 32-bit, 20 at
 *     64-bit. musl's readdir advances by d_reclen, so a record written with
 *     the wrong width's offsets walks off the buffer.
 *
 * Usage: k32fs FILE SIZE DIR NAME   (NAME must be an entry of DIR)
 * Expected: "k32fs: done", exit 0. Every check prints PASS/FAIL. */
#include <sys/stat.h>
#include <sys/types.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int fail;

/* The plain string names (strcmp/strcpy/memcpy/strcat, and the rest of the
 * 27-name set) ARE now in the open 32-bit libc.a(shr.o) export surface (M5
 * task 5 pieces 3+4), so a 32-bit guest can call them through <string.h>.
 * This probe keeps a local eq() only to stay about the stat/dirent paths it
 * exists to test; swapping it for strcmp() is a trivial follow-up. */
static int eq(const char *a, const char *b)
{
	while (*a && *a == *b) {
		a++;
		b++;
	}
	return (unsigned char)*a - (unsigned char)*b;
}

static void chk(int ok, const char *what, const char *fmt, ...)
{
	if (!ok)
		fail = 1;
	printf("%s %s: ", ok ? "PASS" : "FAIL", what);
	if (fmt) {
		va_list ap;
		va_start(ap, fmt);
		vprintf(fmt, ap);
		va_end(ap);
	}
	printf("\n");
}

/* The layout the running program's own headers claim -- the same facts the
 * loader fills. Width-selected so one source serves both runs. */
#if __SIZEOF_POINTER__ == 4
#define STAT_SIZE 116
#define STAT_SIZE_OFF 28
#define DIRENT_HDR 12
#else
#define STAT_SIZE 176
#define STAT_SIZE_OFF 168
#define DIRENT_HDR 20
#endif

int main(int argc, char **argv)
{
	setvbuf(stdout, 0, _IONBF, 0);
	if (argc < 5) {
		printf("usage: k32fs FILE SIZE DIR NAME\n");
		return 2;
	}
	const char *file = argv[1];
	long want = atol(argv[2]);
	const char *dir = argv[3];
	const char *want_name = argv[4];

	/* L1: the struct the program passes to the kernel is the width's own. */
	chk(sizeof(struct stat) == STAT_SIZE, "L1 sizeof(struct stat)",
	    "%zu (want %d)", sizeof(struct stat), STAT_SIZE);
	chk(offsetof(struct stat, st_size) == STAT_SIZE_OFF, "L1 offsetof(st_size)",
	    "%zu (want %d)", offsetof(struct stat, st_size), STAT_SIZE_OFF);
	chk(offsetof(struct dirent, d_name) == DIRENT_HDR, "L1 dirent header",
	    "%zu (want %d)", offsetof(struct dirent, d_name), DIRENT_HDR);

	struct stat st;

	/* L2: stat() -- the path a tool uses to size and type-check a file. */
	memset(&st, 0, sizeof st);
	int r = stat(file, &st);
	chk(r == 0, "L2 stat", "r=%d errno=%d", r, errno);
	chk(S_ISREG(st.st_mode), "L2 st_mode is regular", "0%o", st.st_mode);
	chk(st.st_size == want, "L2 st_size", "%lld (want %ld)", (long long)st.st_size, want);
	chk(st.st_ino != 0, "L2 st_ino", "%llu", (unsigned long long)st.st_ino);
	chk(st.st_nlink >= 1, "L2 st_nlink", "%d", st.st_nlink);
	chk(st.st_blksize > 0, "L2 st_blksize", "%d", st.st_blksize);
	chk(st.st_mtim.tv_sec > 0, "L2 st_mtim.tv_sec", "%d", (int)st.st_mtim.tv_sec);
	chk(st.st_blocks >= 0, "L2 st_blocks", "%d", st.st_blocks);

	/* L3: fstat() on a descriptor -- cat/head size a file this way. */
	int fd = open(file, 0);
	chk(fd >= 0, "L3 open", "fd=%d errno=%d", fd, errno);
	if (fd >= 0) {
		memset(&st, 0, sizeof st);
		r = fstat(fd, &st);
		chk(r == 0, "L3 fstat", "r=%d errno=%d", r, errno);
		chk(st.st_size == want, "L3 st_size", "%lld (want %ld)", (long long)st.st_size, want);
		close(fd);
	}

	/* L4: fstatat() -- the dirfd form. */
	memset(&st, 0, sizeof st);
	r = fstatat(AT_FDCWD, file, &st, 0);
	chk(r == 0, "L4 fstatat", "r=%d errno=%d", r, errno);
	chk(st.st_size == want, "L4 st_size", "%lld (want %ld)", (long long)st.st_size, want);

	/* L5: lstat() on a regular file agrees with stat(). */
	memset(&st, 0, sizeof st);
	r = lstat(file, &st);
	chk(r == 0, "L5 lstat", "r=%d errno=%d", r, errno);
	chk(st.st_size == want, "L5 st_size", "%lld (want %ld)", (long long)st.st_size, want);

	/* L6: readdir() -- the directory walk. d_reclen must advance the cursor
	 * to the next record and d_namlen must match the name. */
	{
		DIR *d = opendir(dir);
		chk(d != 0, "L6 opendir", "errno=%d", errno);
		if (d) {
			int found = 0, n = 0, bad = 0;
			struct dirent *de;
			while ((de = readdir(d)) != 0) {
				n++;
				if (n > 1000)
					break;
				size_t nl = strlen(de->d_name);
				if (de->d_namlen != nl || de->d_reclen < DIRENT_HDR + (int)nl + 1)
					bad++;
				if (eq(de->d_name, want_name))
					found = 1;
				if (n == 1)
					chk(de->d_ino != 0, "L6 first d_ino", "%llu",
					    (unsigned long long)de->d_ino);
			}
			closedir(d);
			chk(found, "L6 readdir found entry", "%s in %s", want_name, dir);
			chk(bad == 0, "L6 dirent records consistent", "%d bad of %d", bad, n);
			chk(n >= 2, "L6 readdir saw entries", "%d", n);
		}
	}

	/* L7: pread() at a NON-zero offset. A 32-bit guest's off_t is a 4-byte
	 * long, and the ppc32 pread64 syscall takes its 64-bit offset as a
	 * register pair -- getting the pair wrong reads from offset 0. */
	{
		int fd2 = open(file, 0);
		char got[8];
		if (fd2 >= 0) {
			ssize_t r = pread(fd2, got, 4, 5);
			chk(r == 4, "L7 pread", "r=%zd errno=%d", r, errno);
			chk(r == 4 && got[0] == '5' && got[1] == '6' && got[2] == '7' && got[3] == '8',
			    "L7 pread at offset 5", "%.4s", r == 4 ? got : "");
			close(fd2);
		}
	}

	if (fail) {
		printf("k32fs: FAIL\n");
		return 1;
	}
	printf("k32fs: done\n");
	return 0;
}