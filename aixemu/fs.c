/* aixemu: AIX file-system kernel calls on Linux. Struct layouts and flag
 * values are measured AIX interface facts (sysroot/abi/ facts files); Linux values
 * are those of powerpc64 (asm/stat.h, asm/fcntl.h). */
#include "sys.h"

long kret(long r);
void set_errno(int e);

/* ---- open flags ---- */
static const u32 oflag_map[][2] = { /* AIX, Linux powerpc */
	{0x8, 0x400},          /* O_APPEND */
	{0x4, 0x800},          /* O_NONBLOCK */
	{0x8000, 0x800},       /* O_NDELAY */
	{0x100, 0x40},         /* O_CREAT */
	{0x200, 0x200},        /* O_TRUNC */
	{0x400, 0x80},         /* O_EXCL */
	{0x800, 0x100},        /* O_NOCTTY */
	{0x10, 0x101000},      /* O_SYNC */
	{0x400000, 0x1000},    /* O_DSYNC */
	{0x80000, 0x4000},     /* O_DIRECTORY */
	{0x1000000, 0x8000},   /* O_NOFOLLOW */
	{0x800000, 0x80000},   /* O_CLOEXEC */
	{0x4000000, 0x10000},  /* O_LARGEFILE */
	{0x8000000, 0x20000},  /* O_DIRECT */
};

static long oflags_to_linux(u64 a)
{
	long l = a & 3; /* O_RDONLY/O_WRONLY/O_RDWR */
	for (size_t i = 0; i < sizeof oflag_map / sizeof oflag_map[0]; i++)
		if (a & oflag_map[i][0])
			l |= oflag_map[i][1];
	return l;
}

static long oflags_to_aix(u64 l)
{
	long a = l & 3;
	for (size_t i = 0; i < sizeof oflag_map / sizeof oflag_map[0]; i++)
		if (oflag_map[i][0] != 0x8000 && (l & oflag_map[i][1]) == oflag_map[i][1])
			a |= oflag_map[i][0];
	return a;
}

long dirfd_to_linux(long fd) { return (int)fd == -2 ? AT_FDCWD : fd; }

/* AIX root overlay: an absolute path P is AIXEMU_ROOT/P when that exists
 * (AIX system files such as /usr/ccs/lib/aix.mk, from the user's own AIX
 * system), otherwise the host's P. Returns a pointer valid until a few more
 * calls (small ring of buffers). */
long xpath(long path)
{
	static const char *root;
	static int init;
	static char ring[4][1024];
	static int next;
	if (!init) {
		root = getenv_host("AIXEMU_ROOT");
		init = 1;
	}
	const char *p = (const char *)path;
	if (!root || !*root || !p || p[0] != '/' || strlen(root) + strlen(p) >= 1024)
		return path;
	char *b = ring[next++ & 3];
	size_t rl = strlen(root);
	memcpy(b, root, rl);
	memcpy(b + rl, p, strlen(p) + 1);
	struct { u64 x[16]; } st;
	if (lsys4(SYS_newfstatat, AT_FDCWD, b, &st, 0x100) < 0)
		return path;
	return (long)b;
}

long k_kopen(long path, long flags, long mode)
{
	return kret(lsys4(SYS_openat, AT_FDCWD, xpath(path), oflags_to_linux(flags), mode));
}
long k_kopenx(long path, long flags, long mode, long ext) { return k_kopen(path, flags, mode); }
long k_kopenxat(long dirfd, long path, long flags, long mode, long ext)
{
	return kret(lsys4(SYS_openat, dirfd_to_linux(dirfd), dirfd == -2 ? xpath(path) : path, oflags_to_linux(flags), mode));
}
long k_close(long fd) { return kret(lsys1(SYS_close, fd)); }
long k_lseek(long fd, long off, long whence) { return kret(lsys3(SYS_lseek, fd, off, whence)); }
/* klseek(fd, off, whence, &result): 0 or -1; the new offset is stored */
long k_klseek(long fd, long off, long whence, long res)
{
	long r = lsys3(SYS_lseek, fd, off, whence);
	if (r < 0)
		return kret(r);
	*(i64 *)res = r;
	return 0;
}

/* kfcntl(fd, cmd, arg): AIX F_DUPFD 0, F_GETFD 1, F_SETFD 2, F_GETFL 3, F_SETFL 4 */
long k_kfcntl(long fd, long cmd, long arg)
{
	switch (cmd) {
	case 0: return kret(lsys3(SYS_fcntl, fd, 0, arg));
	case 1: case 2: return kret(lsys3(SYS_fcntl, fd, cmd, arg)); /* FD_CLOEXEC is 1 on both */
	case 3: {
		long r = lsys2(SYS_fcntl, fd, 3);
		return r < 0 ? kret(r) : oflags_to_aix(r);
	}
	case 4: return kret(lsys3(SYS_fcntl, fd, 4, oflags_to_linux(arg)));
	default:
		set_errno(22);
		return -1;
	}
}

/* ---- stat ---- */
/* Linux struct stat, as qemu's linux-user writes it, per width.
 * 64-bit: the ppc64 layout (linux-user/syscall_defs.h, TARGET_PPC64).
 * 32-bit: qemu-ppc's ppc32 stat64 (TARGET_PPC && !TARGET_PPC64, QEMU_PACKED),
 * reached with fstat64 (197) / fstatat64 (291). The ppc32 `fstat` (108) writes
 * a DIFFERENT, shorter struct, so k_fstatx uses fstat64 at 32-bit. */
#if __SIZEOF_LONG__ == 8
struct lstat64 {
	u64 dev, ino, nlink;
	u32 mode, uid, gid, pad;
	u64 rdev;
	i64 size;
	u64 blksize, blocks, atime, atime_ns, mtime, mtime_ns, ctime, ctime_ns, unused[3];
};
#else
struct lstat64 {
	u64 dev, ino;
	u32 mode, nlink, uid, gid;
	u64 rdev, pad0;
	i64 size;
	i32 blksize;
	u32 pad1;
	i64 blocks;
	i32 atime, atime_ns, mtime, mtime_ns, ctime, ctime_ns;
	u32 unused4, unused5;
};
#endif

static u64 aix_dev(u64 d)
{
	u64 maj = (d >> 8 & 0xfff) | (d >> 32 & ~0xfffUL), min = (d & 0xff) | (d >> 12 & ~0xffUL);
	return maj << 32 | (min & 0xffffffff);
}

static u32 aix_vtype(u32 mode)
{
	switch (mode & 0xf000) {
	case 0x8000: return 1; case 0x4000: return 2; case 0x6000: return 3; case 0x2000: return 4;
	case 0xa000: return 5; case 0xc000: return 6; case 0x1000: return 8; default: return 0;
	}
}

#define PUT(T, off, v) (*(T *)(b + (off)) = (T)(v))

/* AIX 32-bit struct stat: 116 bytes, st_size a 4-byte off_t at +28, no
 * st_ssize/st_padto_ll split (sysroot/abi/abi32/stat.facts, measured on
 * AIX 7.2 TL4 SP2). Every field is 4 bytes except nlink/flag (2). */
#if __SIZEOF_LONG__ == 4
static void fill_stat32(u8 *b, long len, const struct lstat64 *s)
{
	u8 tmp[116];
	u8 *out = b;
	b = tmp;
	memset(b, 0, sizeof tmp);
	PUT(u32, 0, (u32)aix_dev(s->dev));
	PUT(u32, 4, (u32)s->ino);
	PUT(u32, 8, s->mode);
	PUT(u16, 12, s->nlink > 0xffff ? 0xffff : s->nlink);
	PUT(u32, 16, s->uid);
	PUT(u32, 20, s->gid);
	PUT(u32, 24, (u32)aix_dev(s->rdev));
	PUT(i32, 28, s->size > 0x7fffffff ? 0x7fffffff : s->size);
	PUT(i32, 32, s->atime);		/* st_atim: tv_sec, tv_nsec */
	PUT(i32, 36, s->atime_ns);
	PUT(i32, 40, s->mtime);
	PUT(i32, 44, s->mtime_ns);
	PUT(i32, 48, s->ctime);
	PUT(i32, 52, s->ctime_ns);
	PUT(i32, 56, s->blksize);
	PUT(i32, 60, s->blocks);
	PUT(u32, 72, aix_vtype(s->mode));	/* st_type */
	memcpy(out, tmp, len > 0 && len < 116 ? len : 116);
}
#endif

/* AIX 64-bit struct stat / stat64x (176 bytes). Plain stat: st_ssize (int)
 * at 40 and st_size at 168; stat64x: st_size at 40. */
static void fill_stat64(u8 *b, long len, const struct lstat64 *s, int x)
{
	u8 tmp[176];
	u8 *out = b;
	b = tmp;
	memset(b, 0, sizeof tmp);
	PUT(u64, 0, aix_dev(s->dev));
	PUT(u64, 8, s->ino);
	PUT(u32, 16, s->mode);
	PUT(u16, 20, s->nlink > 0xffff ? 0xffff : s->nlink);
	PUT(u32, 24, s->uid);
	PUT(u32, 28, s->gid);
	PUT(u64, 32, aix_dev(s->rdev));
	if (x)
		PUT(i64, 40, s->size);
	else {
		PUT(i32, 40, s->size > 0x7fffffff ? 0x7fffffff : s->size);
		PUT(i64, 168, s->size);
	}
	PUT(i64, 48, s->atime);
	PUT(i32, 56, s->atime_ns);
	PUT(i64, 64, s->mtime);
	PUT(i32, 72, s->mtime_ns);
	PUT(i64, 80, s->ctime);
	PUT(i32, 88, s->ctime_ns);
	PUT(u64, 96, s->blksize);
	PUT(u64, 104, s->blocks);
	PUT(u32, 120, aix_vtype(s->mode));
	memcpy(out, tmp, len > 0 && len < 176 ? len : 176);
}

/* STX_64X (0x10) asks for the 64-bit stat64x layout at EITHER width -- that is
 * what the 32-bit libc's stat64x() requests (176 bytes). A plain request gets
 * the running width's OWN struct stat: 116 bytes at 32-bit, 176 at 64-bit. */
static void fill_aix_stat(u8 *b, long len, const struct lstat64 *s, int x)
{
#if __SIZEOF_LONG__ == 4
	if (!x) {
		fill_stat32(b, len, s);
		return;
	}
#endif
	fill_stat64(b, len, s, x);
}

/* statx(path, buf, len, cmd): STX_LINK 1 = lstat, STX_64X 0x10 = stat64x */
long k_statxat(long dirfd, long path, long buf, long len, long cmd)
{
	struct lstat64 s;
	long r = lsys4(SYS_newfstatat, dirfd_to_linux(dirfd), dirfd == -2 ? xpath(path) : path, &s, (cmd & 1) ? 0x100 : 0);
	if (r < 0)
		return kret(r);
	fill_aix_stat((u8 *)buf, len, &s, (cmd & 0x10) != 0);
	return 0;
}
long k_statx(long path, long buf, long len, long cmd) { return k_statxat(-2, path, buf, len, cmd); }
long k_fstatx(long fd, long buf, long len, long cmd)
{
	struct lstat64 s;
	/* ppc32: fstat (108) writes the short ppc32 struct stat, not the stat64
	 * layout above -- use fstat64 (197), which writes the same struct as
	 * fstatat64 (291) at both widths. */
	long r = lsys2(__SIZEOF_LONG__ == 8 ? SYS_fstat : SYS_fstat64, fd, &s);
	if (r < 0)
		return kret(r);
	fill_aix_stat((u8 *)buf, len, &s, (cmd & 0x10) != 0);
	return 0;
}

/* ---- directories: getdirent(fd, buf, nbytes) -> AIX struct dirent records.
 * AIX's struct dirent is {unsigned long d_offset, ino_t d_ino, unsigned short
 * d_reclen, unsigned short d_namlen, char d_name[]} -- an 8-byte fixed header
 * at 64-bit and 4 at 32-bit (ino_t/d_offset follow the width), so the record
 * layout below is width-selected. Linux getdents64 records are converted; when
 * the AIX buffer is full the directory is repositioned (Linux d_off) to resume
 * at the first entry that did not fit. */
#if __SIZEOF_LONG__ == 8
#define DENT_HDR 20		/* d_offset 0, d_ino 8, d_reclen 16, d_namlen 18 */
#define DENT_ALIGN 8
#else
#define DENT_HDR 12		/* d_offset 0, d_ino 4, d_reclen 8, d_namlen 10 */
#define DENT_ALIGN 4
#endif

long k_getdirent(long fd, long buf, long nbytes)
{
	static u8 lbuf[8192];
	u8 *out = (u8 *)buf;
	long used = 0;
	for (;;) {
		long pos = lsys3(SYS_lseek, fd, 0, 1);
		long want = nbytes < (long)sizeof lbuf ? nbytes : (long)sizeof lbuf;
		long n = lsys3(SYS_getdents64, fd, lbuf, want);
		if (n < 0)
			return used ? used : kret(n);
		if (n == 0)
			return used;
		u64 resume = (u64)pos;
		for (long off = 0; off < n;) {
			u8 *e = lbuf + off;
			const char *name = (const char *)e + 19;
			size_t nl = strlen(name);
			long rec = (DENT_HDR + nl + 1 + DENT_ALIGN - 1) & ~(long)(DENT_ALIGN - 1);
			if (used + rec > nbytes) {
				if (!used) {
					set_errno(22);
					return -1;
				}
				lsys3(SYS_lseek, fd, resume, 0);
				return used;
			}
			u8 *a = out + used;
			memset(a, 0, rec);
#if __SIZEOF_LONG__ == 8
			*(u64 *)a = *(u64 *)(e + 8);	/* d_offset: cookie of the next entry */
			*(u64 *)(a + 8) = *(u64 *)e;	/* d_ino */
#else
			*(u32 *)a = (u32)*(u64 *)(e + 8);
			*(u32 *)(a + 4) = (u32)*(u64 *)e;
#endif
			*(u16 *)(a + DENT_HDR - 4) = (u16)rec;
			*(u16 *)(a + DENT_HDR - 2) = (u16)nl;
			memcpy(a + DENT_HDR, name, nl + 1);
			used += rec;
			resume = *(u64 *)(e + 8);
			off += *(u16 *)(e + 16);
		}
	}
}

/* ---- misc path calls ---- */
long k_access(long path, long mode) { return kret(lsys4(SYS_faccessat, AT_FDCWD, xpath(path), mode, 0)); }
/* accessx(path, mode, who): ACC_SELF 0 checks effective ids */
long k_accessx(long path, long mode, long who)
{
	return kret(lsys4(SYS_faccessat, AT_FDCWD, xpath(path), mode, who == 0 ? 0x200 /* AT_EACCESS */ : 0));
}
long k_faccessat(long dirfd, long path, long mode, long flags)
{
	return kret(lsys4(SYS_faccessat, dirfd_to_linux(dirfd), path, mode, (flags & 1) ? 0x200 : 0));
}
long k_readlink(long path, long buf, long n) { return kret(lsys4(SYS_readlinkat, AT_FDCWD, xpath(path), buf, n)); }
long k_chdir(long path) { return kret(lsys1(SYS_chdir, path)); }
long k_umask(long m) { return lsys1(SYS_umask, m); }
long k_unlink(long path) { return kret(lsys3(SYS_unlinkat, AT_FDCWD, path, 0)); }
long k_rmdir(long path) { return kret(lsys3(SYS_unlinkat, AT_FDCWD, path, 0x200)); }
long k_mkdir(long path, long mode) { return kret(lsys3(SYS_mkdirat, AT_FDCWD, path, mode)); }
long k_rename(long a, long b) { return kret(lsys4(SYS_renameat, AT_FDCWD, a, AT_FDCWD, b)); }
long k_kwritev(long fd, long iov, long n) { return kret(lsys3(SYS_writev, fd, iov, n)); }
long k_kreadv(long fd, long iov, long n) { return kret(lsys3(SYS_readv, fd, iov, n)); }
/* kpread/kpwrite(fd, buf, n, off): a 64-bit file offset. At 64-bit the offset
 * is one register. At 32-bit a 64-bit syscall argument occupies a register
 * PAIR, and qemu-ppc's ppc32 linux-user reads the HIGH word from r7 and the
 * LOW from r8, leaving r6 unused (linux-user/syscall.c TARGET_NR_pread64 with
 * regpairs_aligned() true for PPC32) -- passing the offset in r6 alone makes
 * every read start at offset 0. The guest's off_t is a 32-bit long at 32-bit,
 * so the offset is sign-extended from that word. */
#if __SIZEOF_LONG__ == 8
long k_kpread(long fd, long buf, long n, long off) { return kret(lsys4(SYS_pread64, fd, buf, n, off)); }
long k_kpwrite(long fd, long buf, long n, long off) { return kret(lsys4(SYS_pwrite64, fd, buf, n, off)); }
#else
long k_kpread(long fd, long buf, long n, long off)
{
	i64 o = off;
	return kret(lsys6(SYS_pread64, fd, buf, n, 0, (long)(u32)(o >> 32), (long)(u32)o));
}
long k_kpwrite(long fd, long buf, long n, long off)
{
	i64 o = off;
	return kret(lsys6(SYS_pwrite64, fd, buf, n, 0, (long)(u32)(o >> 32), (long)(u32)o));
}
#endif
long k_pipe(long fds)
{
	int l[2];
	long r = lsys2(SYS_pipe2, l, 0);
	if (r < 0)
		return kret(r);
	((int *)fds)[0] = l[0];
	((int *)fds)[1] = l[1];
	return 0;
}

/* Guest host name (M4 ruling 2): the guest has no AIX host name of its own,
 * so the Linux host's name must not leak through. Default "aixemu",
 * overridable via AIXEMU_NODENAME. k_uname and k_gethostname (ext.c) share
 * this, so the two stay consistent. */
const char *aixemu_nodename(void)
{
	static const char *cached;
	if (!cached) {
		const char *e = getenv_host("AIXEMU_NODENAME");
		cached = e && *e ? e : "aixemu";
	}
	return cached;
}

/* uname(struct utsname *): AIX utsname is 5 x char[32] (sysname, nodename,
 * release, version, machine). Report what AIX 7.2 reports; machine is the
 * VM's 000000000000 (the old 00FA00000000 came from real POWER hardware),
 * and nodename is the guest policy name -- never the Linux host's. */
long k_uname(long buf)
{
	char *b = (char *)buf;
	const char *node = aixemu_nodename();
	size_t l = strlen(node);
	memset(b, 0, 5 * 32);
	memcpy(b, "AIX", 4);
	memcpy(b + 32, node, l > 31 ? 31 : l);
	memcpy(b + 64, "2", 2);
	memcpy(b + 96, "7", 2);
	memcpy(b + 128, "000000000000", 13);
	return 0;
}

/* ---- more file and identity calls ---- */
long k_socketpair(long dom, long type, long proto, long sv)
{
	int l[2];
	long r = lsys4(333, dom, type, proto, l); /* AF_UNIX 1, SOCK_STREAM 1, SOCK_DGRAM 2 on both */
	if (r < 0)
		return kret(r);
	((int *)sv)[0] = l[0];
	((int *)sv)[1] = l[1];
	return 0;
}
/* setuidx/setgidx(which, id): ID_EFFECTIVE 1, ID_REAL 2, ID_SAVED 4 */
static long setx(int nr, long which, long id)
{
	long r = (which & 2) ? id : -1, e = (which & 1) ? id : -1, s = (which & 4) ? id : -1;
	return kret(lsys3(nr, r, e, s));
}
long k_setuidx(long which, long id) { return setx(164, which, id); }
long k_setgidx(long which, long id) { return setx(169, which, id); }
long k_getgroups(long n, long list) { return kret(lsys2(80, n, list)); }
long k_chmod(long path, long mode) { return kret(lsys4(297, AT_FDCWD, path, mode, 0)); }
long k_fchmod(long fd, long mode) { return kret(lsys2(94, fd, mode)); }
long k_chown(long path, long u, long g) { return kret(lsys(289, AT_FDCWD, path, u, g, 0, 0)); }
long k_lchown(long path, long u, long g) { return kret(lsys(289, AT_FDCWD, path, u, g, 0x100, 0)); }
long k_fchown(long fd, long u, long g) { return kret(lsys3(95, fd, u, g)); }
long k_kftruncate(long fd, long len) { return kret(lsys2(93, fd, len)); }
long k_ftruncate(long fd, long len) { return kret(lsys2(93, fd, len)); }
long k_truncate(long path, long len) { return kret(lsys2(92, path, len)); }
long k_fsync(long fd) { return kret(lsys1(118, fd)); }
long k_fchdir(long fd) { return kret(lsys1(133, fd)); }
long k_link(long a, long b) { return kret(lsys(294, AT_FDCWD, a, AT_FDCWD, b, 0, 0)); }
long k_symlink(long a, long b) { return kret(lsys3(295, a, AT_FDCWD, b)); }
long k_creat(long path, long mode) { return kret(lsys4(SYS_openat, AT_FDCWD, path, 0x241, mode)); }
long k_shutdown(long fd, long how) { return kret(lsys2(338, fd, how)); }
