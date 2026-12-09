/* aixemu: AIX socket kernel calls on Linux. AIX interface values are measured
 * facts (sysroot/abi/macros.facts, the sysroot's AIX-marked socket headers);
 * contracts and divergences in docs/abi/aixemu.md. Errno: every failure goes
 * through kret(), which translates the Linux errno to the AIX value
 * (kernel.c's aix_errno_of, built from macros.facts). */
#include "sys.h"

long kret(long r);

struct kimpl {
	const char *name;
	void *fn;
};

/* Linux ppc64 syscall numbers (build/src/musl-1.2.6/arch/powerpc/bits/syscall.h.in;
 * socketpair 333 and shutdown 338 are already used in fs.c). */
#define SYS_socket_ 326
#define SYS_bind_ 327
#define SYS_connect_ 328
#define SYS_listen_ 329
#define SYS_accept_ 330
#define SYS_getsockname_ 331
#define SYS_getpeername_ 332
#define SYS_send_ 334
#define SYS_sendto_ 335
#define SYS_recv_ 336
#define SYS_recvfrom_ 337
#define SYS_setsockopt_ 339
#define SYS_getsockopt_ 340
#define SYS_sendmsg_ 341
#define SYS_recvmsg_ 342

/* ---- sockaddr conversion ----
 * AIX sockaddr is {u8 sa_len, u8 sa_family, ...}; Linux is {u16 sa_family
 * (big-endian), ...}. Every AIX family is < 256 (macros.facts), so the Linux
 * family word is just the AIX sa_family byte in the low half. Input: the
 * caller's buffer is not modified — the address is converted into a stack
 * copy with the sa_len byte zeroed. Output: Linux writes the family word;
 * the AIX sa_len byte is restored to the actual length (BSD convention,
 * verified on AIX: accept1/ngetsockname fill len=16 in/out). */
#define SA_MAX 128 /* Linux sockaddr_storage; the only larger AIX sockaddr is
		    * sockaddr_un (1026), capped below for AF_UNIX */

static void *sa_in(u8 *dst, const void *src, unsigned len, unsigned *out_len)
{
	unsigned n = len < SA_MAX ? len : SA_MAX;
	/* Linux sockaddr_un is 110 bytes and bind() rejects a larger addrlen
	 * for AF_UNIX (measured: EINVAL); an AIX sockaddr_un is 1026. */
	if (n > 110 && len > 1 && ((const u8 *)src)[1] == 1 /* AF_UNIX */)
		n = 110;
	memcpy(dst, src, n);
	dst[0] = 0;
	*out_len = n;
	return dst;
}

static void sa_out(void *sa, unsigned len)
{
	if (len)
		((u8 *)sa)[0] = (u8)len;
}

/* ---- lifecycle ---- */
long k_socket(long dom, long type, long proto)
{
	return kret(lsys3(SYS_socket_, dom, type, proto));
}

long k_bind(long fd, long addr, long len)
{
	u8 lbuf[SA_MAX];
	unsigned ll;
	void *la = sa_in(lbuf, (const void *)addr, (unsigned)len, &ll);
	return kret(lsys3(SYS_bind_, fd, (long)la, (long)ll));
}

long k_listen(long fd, long backlog)
{
	return kret(lsys2(SYS_listen_, fd, backlog));
}

long k_connext(long fd, long addr, long len)
{
	u8 lbuf[SA_MAX];
	unsigned ll;
	void *la = sa_in(lbuf, (const void *)addr, (unsigned)len, &ll);
	return kret(lsys3(SYS_connect_, fd, (long)la, (long)ll));
}

/* accept1(fd, addr, len): len is in/out (the buffer size, then the actual
 * address length; verified on AIX: 16 in/out for sockaddr_in). */
long k_accept1(long fd, long addr, long lenp)
{
	unsigned *len = (unsigned *)lenp;
	long r = lsys3(SYS_accept_, fd, addr, len ? (long)len : 0);
	if (r < 0)
		return kret(r);
	if (len)
		sa_out((void *)addr, *len);
	return r;
}

long k_ngetsockname(long fd, long addr, long lenp)
{
	unsigned *len = (unsigned *)lenp;
	long r = lsys3(SYS_getsockname_, fd, addr, len ? (long)len : 0);
	if (r < 0)
		return kret(r);
	if (len)
		sa_out((void *)addr, *len);
	return r;
}

long k_ngetpeername(long fd, long addr, long lenp)
{
	unsigned *len = (unsigned *)lenp;
	long r = lsys3(SYS_getpeername_, fd, addr, len ? (long)len : 0);
	if (r < 0)
		return kret(r);
	if (len)
		sa_out((void *)addr, *len);
	return r;
}

/* ---- data transfer ----
 * MSG_* values are identical on AIX and Linux (macros.facts) except
 * MSG_NOSIGNAL: AIX 256, Linux 0x4000. */
static long mflags(long f)
{
	return (f & 256) ? (f & ~256L) | 0x4000 : f;
}

long k__esend(long fd, long buf, long len, long flags)
{
	return kret(lsys4(SYS_send_, fd, buf, len, mflags(flags)));
}

long k__erecv(long fd, long buf, long len, long flags)
{
	return kret(lsys4(SYS_recv_, fd, buf, len, flags));
}

long k__esendto(long fd, long buf, long len, long flags, long addr, long alen)
{
	u8 lbuf[SA_MAX];
	unsigned ll = 0;
	void *la = addr ? sa_in(lbuf, (const void *)addr, (unsigned)alen, &ll) : NULL;
	return kret(lsys6(SYS_sendto_, fd, buf, len, mflags(flags), (long)la, (long)ll));
}

/* Divergence from the real AIX kernel (VM probe 2026-12-09): _enrecvfrom
 * there did NOT fill the sender address (*fromlen stayed 0, from all-zero) —
 * and Linux TCP recvmsg does not either (msg_namelen stays 0; measured on
 * kernel 6.14, both ends of a connected pair; UDP is filled by the kernel).
 * aixemu fills it POSIX-style via a getpeername fallback when the kernel
 * left it empty, so the ksocket-io from-address check passes. A fromlen
 * smaller than the peer address is reported capped (no over-report). */
long k__enrecvfrom(long fd, long buf, long len, long flags, long from, long fromlenp)
{
	unsigned *fl = (unsigned *)fromlenp;
	unsigned cap = fl ? *fl : 0;
	long r = lsys6(SYS_recvfrom_, fd, buf, len, mflags(flags), from, fl ? (long)fl : 0);
	if (r < 0)
		return kret(r);
	if (fl && from) {
		if (*fl) {
			sa_out((void *)from, *fl);
		} else {
			u8 lbuf[SA_MAX];
			unsigned pl = SA_MAX;
			if (lsys3(SYS_getpeername_, fd, (long)lbuf, (long)&pl) >= 0) {
				unsigned n = pl < cap ? pl : cap;
				memcpy((void *)from, lbuf, n);
				*fl = n;
				sa_out((void *)from, n);
			}
		}
	}
	return r;
}

/* The msghdr layouts DIFFER. AIX (48 bytes): name@+0, namelen@+8 (u32),
 * iov@+16, iovlen@+24 (int), control@+32, controllen@+40 (unsigned),
 * flags@+44 (int). Kernel/qemu (56 bytes — musl's __pad1/__pad2 split and
 * sendmsg.c zeroing them prove it, as does qemu's target_msghdr):
 * name@+0, namelen@+8 (4), iov@+16, iovlen@+24 (8), control@+32,
 * controllen@+40 (8), flags@+48 (4). Passing the AIX struct straight
 * through would make the kernel read (controllen<<32)|flags as
 * msg_controllen and write msg_flags 4 bytes past the struct (observed:
 * SIGSEGV in the ksocket-io msg_flags check). Convert: zero-extend
 * iovlen/controllen, flags +44 -> +48, and after recvmsg copy
 * namelen/controllen/flags back to the AIX offsets. Control messages
 * beyond this plumbing are out of scope (SCM_RIGHTS untested; an AIX
 * cmsghdr is 12 bytes vs qemu's 16-byte target_cmsghdr — qemu skips cmsg
 * conversion below 16). */
struct kmsghdr {
	void *name;     /* +0 */
	u32 namelen;    /* +8 */
	u32 pad;        /* +12 */
	void *iov;      /* +16 */
	u64 iovlen;     /* +24 */
	void *control;  /* +32 */
	u64 controllen; /* +40 */
	u32 flags;      /* +48 */
	u32 pad2;       /* +52 */
};

static void msg_in(struct kmsghdr *m, const u8 *src)
{
	m->name = *(void **)(src + 0);
	m->namelen = *(const u32 *)(src + 8);
	m->pad = 0;
	m->iov = *(void **)(src + 16);
	m->iovlen = *(const u32 *)(src + 24);      /* zero-extend AIX int */
	m->control = *(void **)(src + 32);
	m->controllen = *(const u32 *)(src + 40);  /* zero-extend AIX unsigned */
	m->flags = *(const u32 *)(src + 44);       /* AIX +44 -> kernel +48 */
	m->pad2 = 0;
}

long k__esendmsg(long fd, long msg, long flags)
{
	struct kmsghdr m;
	u8 sav[SA_MAX];
	msg_in(&m, (const u8 *)msg);
	if (m.name && m.namelen) {
		unsigned ll;
		m.name = sa_in(sav, m.name, m.namelen, &ll);
		m.namelen = ll;
	}
	return kret(lsys3(SYS_sendmsg_, fd, (long)&m, mflags(flags)));
}

long k__enrecvmsg(long fd, long msg, long flags)
{
	struct kmsghdr m;
	msg_in(&m, (const u8 *)msg);
	/* msg_name here is the caller's output buffer: the kernel fills it
	 * directly (no input conversion); sa_len is restored afterwards. */
	long r = lsys3(SYS_recvmsg_, fd, (long)&m, flags);
	if (r < 0)
		return kret(r);
	if (m.name && m.namelen)
		sa_out(m.name, m.namelen);
	u8 *dst = (u8 *)msg;
	*(u32 *)(dst + 8) = (u32)m.namelen;
	*(u32 *)(dst + 40) = (u32)m.controllen;
	*(u32 *)(dst + 44) = m.flags;
	return r;
}

/* ---- options ----
 * AIX socket option numbers differ from Linux (sysroot sys/socket.h, the
 * AIX-marked values; SOL_SOCKET is 0xffff on AIX, 1 on Linux). Levels other
 * than SOL_SOCKET (the IPPROTO_* values) are identical on both. Unknown
 * options pass through. getsockopt read-backs follow Linux semantics (the
 * actual value); the real AIX kernel returned the option number for some
 * options (VM probe 2026-12-09: SO_REUSEADDR val=4, SO_KEEPALIVE val=8) —
 * recorded, not chased. Value layouts pass through: struct timeval is the
 * same on both; struct linger is NOT (AIX 2 x short, Linux 2 x int) —
 * recorded in docs/abi/aixemu.md. */
static const u32 so_map[][2] = { /* AIX, Linux powerpc */
	{1, 1},       /* SO_DEBUG */
	{2, 30},      /* SO_ACCEPTCONN */
	{4, 2},       /* SO_REUSEADDR */
	{8, 9},       /* SO_KEEPALIVE */
	{16, 5},      /* SO_DONTROUTE */
	{32, 6},      /* SO_BROADCAST */
	{128, 13},    /* SO_LINGER */
	{256, 10},    /* SO_OOBINLINE */
	{512, 15},    /* SO_REUSEPORT */
	{4097, 7},    /* SO_SNDBUF */
	{4098, 8},    /* SO_RCVBUF */
	{4099, 19},   /* SO_SNDLOWAT */
	{4100, 18},   /* SO_RCVLOWAT */
	{4101, 21},   /* SO_SNDTIMEO */
	{4102, 20},   /* SO_RCVTIMEO */
	{4103, 4},    /* SO_ERROR */
	{4104, 3},    /* SO_TYPE */
};

static long so_opt(long opt)
{
	for (size_t i = 0; i < sizeof so_map / sizeof so_map[0]; i++)
		if (so_map[i][0] == (u32)opt)
			return so_map[i][1];
	return opt;
}

static long so_level(long lev)
{
	return lev == 0xffff ? 1 : lev; /* SOL_SOCKET */
}

long k_setsockopt(long fd, long lev, long opt, long val, long len)
{
	return kret(lsys5(SYS_setsockopt_, fd, so_level(lev), so_opt(opt), val, len));
}

long k_getsockopt(long fd, long lev, long opt, long val, long lenp)
{
	return kret(lsys5(SYS_getsockopt_, fd, so_level(lev), so_opt(opt), val, lenp));
}

const struct kimpl aixemu_kimpls_sock[] = {
	{"socket", k_socket}, {"bind", k_bind}, {"listen", k_listen},
	{"connext", k_connext}, {"accept1", k_accept1},
	{"ngetsockname", k_ngetsockname}, {"ngetpeername", k_ngetpeername},
	/* libc passes getsockname/getpeername through from the kernel (as AIX
	 * does); treated as the n-variants *(assumed; the VM probes cover the
	 * n-variants only)*. */
	{"getsockname", k_ngetsockname}, {"getpeername", k_ngetpeername},
	{"_esend", k__esend}, {"_erecv", k__erecv},
	{"_esendto", k__esendto}, {"_enrecvfrom", k__enrecvfrom},
	{"_esendmsg", k__esendmsg}, {"_enrecvmsg", k__enrecvmsg},
	{"setsockopt", k_setsockopt}, {"getsockopt", k_getsockopt},
	{0, 0},
};