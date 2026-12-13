/* aixemu: AIX socket kernel calls on Linux. AIX interface values are measured
 * facts (sysroot/abi/macros.facts, the sysroot's AIX-marked socket headers);
 * contracts and divergences in docs/abi/aixemu.md. Errno: every failure goes
 * through kret(), which translates the Linux errno to the AIX value
 * (kernel.c's aix_errno_of, built from macros.facts). */
#include "sys.h"

long kret(long r);
int aix_errno_of(long linux_errno);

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

/* Linux errno values returned through kret() (asm-generic/errno*.h; powerpc
 * only differs for EDEADLOCK). kret maps them to AIX: EFAULT 14, EINVAL 22,
 * ENAMETOOLONG 86, ENOPROTOOPT 61 (macros.facts). */
#define LNX_EFAULT 14
#define LNX_EINVAL 22
#define LNX_ENAMETOOLONG 36
#define LNX_ENOPROTOOPT 92

/* ---- sockaddr conversion ----
 * AIX sockaddr is {u8 sa_len, u8 sa_family, ...}; Linux is {u16 sa_family
 * (big-endian), ...}. Every family is < 256 on both, so the Linux family
 * word is the sa_family byte in the low half; the value itself differs for
 * AF_INET6 (AIX 24, Linux 10; macros.facts) and is translated both ways.
 * AF_UNSPEC/AF_UNIX/AF_INET (0/1/2) are equal; other families pass through.
 * Input: the caller's buffer is not modified; the address is converted
 * into a stack copy with the sa_len byte zeroed. Output: Linux writes the
 * family word; the AIX sa_len byte is restored to the actual length (BSD
 * convention, verified on AIX: accept1/ngetsockname fill len=16 in/out). */
#define SA_MAX 128 /* Linux sockaddr_storage: holds every non-AF_UNIX address */
/* The largest AIX sockaddr is sockaddr_storage: 1288 bytes (sysroot
 * structs/sockaddr_storage.h: 2 + 6 + long + 1265, 8-aligned). A longer
 * addrlen fails EINVAL *(assumed)*. sockaddr_un is 1025 (sun_path 1023). */
#define SA_AIX_MAX 1288
#define SUN_PATH_LIN 108 /* Linux sun_path (linux/un.h) */

static long af_lin(long af) { return af == 24 ? 10 : af; } /* AF_INET6 */
static long af_aix(long af) { return af == 10 ? 24 : af; }

/* Converts an input address into dst; returns 0 or a negative Linux errno. */
static long sa_in(u8 *dst, const void *src, unsigned len, unsigned *out_len)
{
	*out_len = 0;
	if (len == 0)
		return 0; /* the kernel decides (EINVAL for bind/connect) */
	if (!src)
		return -LNX_EFAULT;
	if (len > SA_AIX_MAX)
		return -LNX_EINVAL;
	const u8 *s = src;
	unsigned n = len < SA_MAX ? len : SA_MAX;
	/* An AIX sockaddr_un path may be up to 1023 bytes; Linux takes 108
	 * (and rejects an addrlen over 110 with EINVAL, measured). A path that
	 * does not fit fails ENAMETOOLONG *(assumed)* rather than binding a
	 * truncated name. */
	if (len > 2 + SUN_PATH_LIN && s[1] == 1 /* AF_UNIX */) {
		unsigned pl = 0;
		while (2 + pl < len && s[2 + pl])
			pl++;
		if (pl > SUN_PATH_LIN)
			return -LNX_ENAMETOOLONG;
		n = 2 + SUN_PATH_LIN;
	}
	memcpy(dst, s, n);
	dst[0] = 0;
	if (n > 1)
		dst[1] = (u8)af_lin(dst[1]);
	*out_len = n;
	return 0;
}

/* cap is the caller's buffer size, len the address length the kernel
 * reported (it copies min(cap, len) bytes). Nothing is written past cap.
 * accept1/ngetsockname/ngetpeername/_enrecvmsg then report len, the full
 * address length, even when cap was smaller (Linux semantics; AIX recorded
 * only for a full-size buffer, so *(assumed)*). _enrecvfrom follows the
 * recorded AIX rule instead (see there). */
static void sa_out(void *sa, unsigned cap, unsigned len)
{
	unsigned n = len < cap ? len : cap;
	if (n > 0)
		((u8 *)sa)[0] = (u8)len;
	if (n > 1)
		((u8 *)sa)[1] = (u8)af_aix(((u8 *)sa)[1]);
}

/* ---- lifecycle ---- */
long k_socket(long dom, long type, long proto)
{
	return kret(lsys3(SYS_socket_, af_lin(dom), type, proto));
}

long k_bind(long fd, long addr, long len)
{
	u8 lbuf[SA_MAX];
	unsigned ll;
	long e = sa_in(lbuf, (const void *)addr, (unsigned)len, &ll);
	if (e < 0)
		return kret(e);
	return kret(lsys3(SYS_bind_, fd, (long)lbuf, (long)ll));
}

long k_listen(long fd, long backlog)
{
	return kret(lsys2(SYS_listen_, fd, backlog));
}

long k_connext(long fd, long addr, long len)
{
	u8 lbuf[SA_MAX];
	unsigned ll;
	long e = sa_in(lbuf, (const void *)addr, (unsigned)len, &ll);
	if (e < 0)
		return kret(e);
	return kret(lsys3(SYS_connect_, fd, (long)lbuf, (long)ll));
}

/* accept1(fd, addr, len): len is in/out (the buffer size, then the actual
 * address length; verified on AIX: 16 in/out for sockaddr_in). */
long k_accept1(long fd, long addr, long lenp)
{
	unsigned *len = (unsigned *)lenp;
	unsigned cap = len ? *len : 0;
	long r = lsys3(SYS_accept_, fd, addr, len ? (long)len : 0);
	if (r < 0)
		return kret(r);
	if (len && addr)
		sa_out((void *)addr, cap, *len);
	return r;
}

long k_ngetsockname(long fd, long addr, long lenp)
{
	unsigned *len = (unsigned *)lenp;
	unsigned cap = len ? *len : 0;
	long r = lsys3(SYS_getsockname_, fd, addr, len ? (long)len : 0);
	if (r < 0)
		return kret(r);
	if (len && addr)
		sa_out((void *)addr, cap, *len);
	return r;
}

long k_ngetpeername(long fd, long addr, long lenp)
{
	unsigned *len = (unsigned *)lenp;
	unsigned cap = len ? *len : 0;
	long r = lsys3(SYS_getpeername_, fd, addr, len ? (long)len : 0);
	if (r < 0)
		return kret(r);
	if (len && addr)
		sa_out((void *)addr, cap, *len);
	return r;
}

/* ---- data transfer ----
 * MSG_* values (AIX from macros.facts, Linux from musl sys/socket.h):
 * OOB/PEEK/DONTROUTE (1/2/4) are equal; the others differ and are
 * translated. Unlisted AIX input bits are dropped: passing them through
 * would turn on unrelated Linux flags (0x800 is MSG_CONFIRM, 0x8000
 * MSG_MORE). On output (recvmsg msg_flags) only the listed Linux bits are
 * reported. */
static const u32 msg_map[][2] = { /* AIX, Linux */
	{1, 0x1},       /* MSG_OOB */
	{2, 0x2},       /* MSG_PEEK */
	{4, 0x4},       /* MSG_DONTROUTE */
	{8, 0x80},      /* MSG_EOR */
	{16, 0x20},     /* MSG_TRUNC */
	{32, 0x8},      /* MSG_CTRUNC */
	{64, 0x100},    /* MSG_WAITALL */
	{256, 0x4000},  /* MSG_NOSIGNAL */
	{512, 0x10000}, /* MSG_WAITFORONE */
	{4096, 0x4000}, /* MSG_NOERROR (shares the Linux bit with MSG_NOSIGNAL,
	                 * by direction: send vs recv) */
};
#define NMSG (sizeof msg_map / sizeof msg_map[0])

static long mflags(long f)
{
	long out = 0;
	for (size_t i = 0; i < NMSG; i++)
		if (f & msg_map[i][0])
			out |= msg_map[i][1];
	return out;
}

static u32 mflags_out(u32 f)
{
	u32 out = 0;
	for (size_t i = 0; i < NMSG; i++)
		if (f & msg_map[i][1])
			out |= msg_map[i][0];
	return out;
}

long k__esend(long fd, long buf, long len, long flags)
{
	return kret(lsys4(SYS_send_, fd, buf, len, mflags(flags)));
}

long k__erecv(long fd, long buf, long len, long flags)
{
	return kret(lsys4(SYS_recv_, fd, buf, len, mflags(flags)));
}

long k__esendto(long fd, long buf, long len, long flags, long addr, long alen)
{
	u8 lbuf[SA_MAX];
	unsigned ll = 0;
	if (addr || alen) {
		long e = sa_in(lbuf, (const void *)addr, (unsigned)alen, &ll);
		if (e < 0)
			return kret(e);
	}
	return kret(lsys6(SYS_sendto_, fd, buf, len, mflags(flags), ll ? (long)lbuf : 0, (long)ll));
}

/* Divergence from the real AIX kernel (VM probe 2026-12-09): _enrecvfrom
 * there did NOT fill the sender address on connected TCP (*fromlen stayed
 * 0, from all-zero), and Linux TCP recvmsg does not either (msg_namelen
 * stays 0; measured on kernel 6.14, both ends of a connected pair; UDP is
 * filled by the kernel). aixemu fills it POSIX-style via a getpeername
 * fallback when the kernel left it empty. *fromlen follows the AIX rule
 * recorded for UDP (docs/abi/aixlibc.md, Sockets) on both paths: at most
 * the caller's capacity is written; the reported length is the full
 * address length, or 0 when the capacity was 0 (in=0 -> out=0, in=4 ->
 * partial fill and out=16, in>=16 -> out=16). */
long k__enrecvfrom(long fd, long buf, long len, long flags, long from, long fromlenp)
{
	unsigned *fl = (unsigned *)fromlenp;
	unsigned cap = fl ? *fl : 0;
	long r = lsys6(SYS_recvfrom_, fd, buf, len, mflags(flags), from, fl ? (long)fl : 0);
	if (r < 0)
		return kret(r);
	if (fl && from) {
		if (*fl) {
			sa_out((void *)from, cap, *fl);
			if (cap == 0)
				*fl = 0;
		} else if (cap) {
			u8 lbuf[SA_MAX];
			unsigned pl = SA_MAX;
			if (lsys3(SYS_getpeername_, fd, (long)lbuf, (long)&pl) >= 0) {
				unsigned n = pl < cap ? pl : cap;
				memcpy((void *)from, lbuf, n);
				sa_out((void *)from, cap, pl);
				*fl = pl;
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
	if (!msg)
		return kret(-LNX_EFAULT);
	msg_in(&m, (const u8 *)msg);
	if (m.name && m.namelen) {
		unsigned ll;
		long e = sa_in(sav, m.name, m.namelen, &ll);
		if (e < 0)
			return kret(e);
		m.name = sav;
		m.namelen = ll;
	}
	return kret(lsys3(SYS_sendmsg_, fd, (long)&m, mflags(flags)));
}

long k__enrecvmsg(long fd, long msg, long flags)
{
	struct kmsghdr m;
	if (!msg)
		return kret(-LNX_EFAULT);
	msg_in(&m, (const u8 *)msg);
	unsigned cap = m.namelen;
	/* msg_name here is the caller's output buffer: the kernel fills it
	 * directly (no input conversion); sa_len is restored afterwards. */
	long r = lsys3(SYS_recvmsg_, fd, (long)&m, mflags(flags));
	if (r < 0)
		return kret(r);
	if (m.name && m.namelen)
		sa_out(m.name, cap, m.namelen);
	u8 *dst = (u8 *)msg;
	*(u32 *)(dst + 8) = (u32)m.namelen;
	*(u32 *)(dst + 40) = (u32)m.controllen;
	*(u32 *)(dst + 44) = mflags_out(m.flags);
	return r;
}

/* ---- options ----
 * Option numbers differ between AIX and Linux at every level, so each
 * supported option goes through a table. At SOL_SOCKET, IPPROTO_IP,
 * IPPROTO_TCP and IPPROTO_IPV6 an option missing from the table fails
 * ENOPROTOOPT instead of reaching Linux as some unrelated option. Other
 * levels (e.g. IPPROTO_UDP) pass through untranslated *(assumed)*. The
 * levels are equal (IPPROTO_IP 0, IPPROTO_TCP 6, IPPROTO_IPV6 41) except
 * SOL_SOCKET (AIX 0xffff, Linux 1).
 * AIX numbers: sysroot/abi/macros.facts. Linux numbers: SOL_SOCKET from
 * powerpc64 (musl arch/powerpc64/bits/socket.h, which differs from the
 * generic header for SO_RCVLOWAT..SO_SNDTIMEO); the others from
 * linux/in.h, linux/tcp.h and linux/in6.h (the same on every arch).
 *
 * Only options whose value layout is the same on both sides, or that are
 * converted, are mapped. Same: int values; struct linger (2 x int:
 * typedefs.facts size 8, align 4); IP_OPTIONS (raw option bytes);
 * IP_MULTICAST_IF (struct in_addr); IP_MULTICAST_TTL/LOOP (Linux accepts
 * the BSD u_char as well as an int); struct ip_mreq and struct ipv6_mreq
 * (BSD and RFC 3493 layouts, as on Linux *(assumed)*: no AIX fact yet).
 * Converted: SO_RCVTIMEO/SO_SNDTIMEO (struct timeval, below) and the
 * SO_ERROR value (an errno). Not mapped: the ip_mreq_source options (AIX
 * order is multiaddr, sourceaddr, interface per sysroot
 * structs/ip_mreq_source.h; Linux puts interface second), IPV6_ADDRFORM
 * (its value is an address family), and the IP_RECV* / IPV6_RECV* /
 * IPV6_PKTINFO-style options, whose data arrives as control messages that
 * aixemu does not convert.
 *
 * getsockopt read-backs follow Linux semantics (the actual value); the
 * real AIX kernel returns the option number for enabled SOL_SOCKET boolean
 * flags (docs/abi/aixlibc.md, Sockets: SO_REUSEADDR val=4, SO_KEEPALIVE
 * val=8). Recorded, not emulated. */
static const u32 so_map[][2] = { /* AIX, Linux powerpc64 */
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
	{4099, 17},   /* SO_SNDLOWAT */
	{4100, 16},   /* SO_RCVLOWAT */
	{4101, 19},   /* SO_SNDTIMEO */
	{4102, 18},   /* SO_RCVTIMEO */
	{4103, 4},    /* SO_ERROR */
	{4104, 3},    /* SO_TYPE */
	{4106, 35},   /* SO_TIMESTAMPNS (its control messages are not converted) */
};

static const u32 ip_map[][2] = { /* AIX, Linux (linux/in.h) */
	{1, 4},   /* IP_OPTIONS */
	{2, 3},   /* IP_HDRINCL */
	{3, 1},   /* IP_TOS */
	{4, 2},   /* IP_TTL */
	{9, 32},  /* IP_MULTICAST_IF */
	{10, 33}, /* IP_MULTICAST_TTL */
	{11, 34}, /* IP_MULTICAST_LOOP */
	{12, 35}, /* IP_ADD_MEMBERSHIP */
	{13, 36}, /* IP_DROP_MEMBERSHIP */
};

static const u32 tcp_map[][2] = { /* AIX, Linux (linux/tcp.h) */
	{1, 1},  /* TCP_NODELAY */
	{2, 2},  /* TCP_MAXSEG */
	{17, 4}, /* TCP_KEEPIDLE */
	{18, 5}, /* TCP_KEEPINTVL */
	{19, 6}, /* TCP_KEEPCNT */
};

static const u32 ip6_map[][2] = { /* AIX, Linux (linux/in6.h) */
	{4, 16},  /* IPV6_UNICAST_HOPS */
	{9, 17},  /* IPV6_MULTICAST_IF */
	{10, 18}, /* IPV6_MULTICAST_HOPS */
	{11, 19}, /* IPV6_MULTICAST_LOOP */
	{12, 20}, /* IPV6_JOIN_GROUP */
	{13, 21}, /* IPV6_LEAVE_GROUP */
	{37, 26}, /* IPV6_V6ONLY */
	{39, 7},  /* IPV6_CHECKSUM */
	{43, 67}, /* IPV6_TCLASS */
	{45, 62}, /* IPV6_DONTFRAG */
};

#define OPTMAP(lv, t) {lv, t, sizeof t / sizeof t[0]}
static const struct {
	long lev;
	const u32 (*map)[2];
	size_t n;
} opt_maps[] = {
	OPTMAP(0xffff, so_map), OPTMAP(0, ip_map), OPTMAP(6, tcp_map), OPTMAP(41, ip6_map),
};

/* The Linux option number, or -1 for an option unknown at a mapped level. */
static long opt_lin(long lev, long opt)
{
	for (size_t i = 0; i < sizeof opt_maps / sizeof opt_maps[0]; i++) {
		if (opt_maps[i].lev != lev)
			continue;
		for (size_t j = 0; j < opt_maps[i].n; j++)
			if (opt_maps[i].map[j][0] == (u32)opt)
				return opt_maps[i].map[j][1];
		return -1;
	}
	return opt;
}

static long so_level(long lev)
{
	return lev == 0xffff ? 1 : lev; /* SOL_SOCKET */
}

/* SO_SNDTIMEO/SO_RCVTIMEO (AIX 4101/4102) take a struct timeval, which
 * differs at 64-bit: AIX 64-bit is 16 bytes with an int tv_usec at +8 and 4
 * bytes of padding (typedefs.facts: size 16, align 8; alltypes.facts:
 * suseconds_t is int); Linux ppc64 has a long tv_usec at +8. At 32-bit both
 * are 8 bytes (abi32/alltypes.facts: time_t and suseconds_t are 4 bytes;
 * Linux ppc32 timeval likewise), so the value passes through unchanged.
 * Guest width equals loader width (build.sh builds both loaders), hence
 * __SIZEOF_LONG__ selects. */
static int is_timeo(long lev, long opt)
{
	return lev == 0xffff && (opt == 4101 || opt == 4102);
}

#if __SIZEOF_LONG__ == 8
struct aix_timeval {
	i64 sec;
	i32 usec;
	i32 pad;
};
#endif /* __SIZEOF_LONG__ == 8 */

long k_setsockopt(long fd, long lev, long opt, long val, long len)
{
	long lopt = opt_lin(lev, opt);
	if (lopt < 0)
		return kret(-LNX_ENOPROTOOPT);
	/* A negative optlen must not wrap past the size check below (both
	 * widths: a (u32) cast would make it look huge). */
	if (is_timeo(lev, opt) && len < 0)
		return kret(-LNX_EINVAL);
#if __SIZEOF_LONG__ == 8
	if (is_timeo(lev, opt)) {
		struct aix_timeval a;
		i64 ltv[2];
		if (!val)
			return kret(-LNX_EFAULT);
		if ((u32)len < sizeof a) /* as Linux does for its own struct */
			return kret(-LNX_EINVAL);
		memcpy(&a, (const void *)val, sizeof a);
		ltv[0] = a.sec;
		ltv[1] = a.usec;
		return kret(lsys5(SYS_setsockopt_, fd, 1, lopt, (long)ltv, (long)sizeof ltv));
	}
#endif /* __SIZEOF_LONG__ == 8: 32-bit passes val/len through unchanged */
	return kret(lsys5(SYS_setsockopt_, fd, so_level(lev), lopt, val, len));
}

long k_getsockopt(long fd, long lev, long opt, long val, long lenp)
{
	long lopt = opt_lin(lev, opt);
	if (lopt < 0)
		return kret(-LNX_ENOPROTOOPT);
	/* As in k_setsockopt: a negative *optlen must not wrap huge. */
	if (is_timeo(lev, opt) && lenp && *(i32 *)lenp < 0)
		return kret(-LNX_EINVAL);
#if __SIZEOF_LONG__ == 8
	if (is_timeo(lev, opt)) {
		struct aix_timeval a;
		i64 ltv[2];
		u32 ll = sizeof ltv;
		if (!val || !lenp)
			return kret(-LNX_EFAULT);
		long r = lsys5(SYS_getsockopt_, fd, 1, lopt, (long)ltv, (long)&ll);
		if (r < 0)
			return kret(r);
		a.sec = ltv[0];
		a.usec = (i32)ltv[1];
		a.pad = 0;
		/* Like every getsockopt: at most the caller's length is written
		 * and *optlen reports what was written (16 for a full buffer).
		 * Truncating an under-size buffer instead of Linux's EINVAL is
		 * *(assumed)* for the AIX side. */
		u32 cap = *(u32 *)lenp;
		u32 n = cap < sizeof a ? cap : (u32)sizeof a;
		memcpy((void *)val, &a, n);
		*(u32 *)lenp = n;
		return 0;
	}
#endif /* __SIZEOF_LONG__ == 8: 32-bit passes the kernel result through */
	long r = lsys5(SYS_getsockopt_, fd, so_level(lev), lopt, val, lenp);
	if (r < 0)
		return kret(r);
	/* SO_ERROR returns a pending Linux errno in val: report the AIX value. */
	if (lev == 0xffff && opt == 4103 && val && lenp
	    && *(unsigned *)lenp >= sizeof(int) && *(int *)val > 0)
		*(int *)val = aix_errno_of(*(int *)val);
	return r;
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