/* aixemu: AIX socket kernel calls on Linux. AIX interface values are measured
 * facts (sysroot/abi/macros.facts, the sysroot's AIX-marked socket headers);
 * contracts and divergences in docs/abi/aixemu.md. Errno: every failure goes
 * through kret(), which translates the Linux errno to the AIX value
 * (kernel.c's aix_errno_of, built from macros.facts). */
#include "sys.h"

long kret(long r);

/* Linux ppc64 syscall numbers (build/src/musl-1.2.6/arch/powerpc/bits/syscall.h.in;
 * socketpair 333 and shutdown 338 are already used in fs.c). */
#define SYS_socket_ 326
#define SYS_bind_ 327
#define SYS_connect_ 328
#define SYS_listen_ 329
#define SYS_accept_ 330
#define SYS_getsockname_ 331
#define SYS_getpeername_ 332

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

struct kimpl {
	const char *name;
	void *fn;
};

const struct kimpl aixemu_kimpls_sock[] = {
	{"socket", k_socket}, {"bind", k_bind}, {"listen", k_listen},
	{"connext", k_connext}, {"accept1", k_accept1},
	{"ngetsockname", k_ngetsockname}, {"ngetpeername", k_ngetpeername},
	/* libc passes getsockname/getpeername through from the kernel (as AIX
	 * does); treated as the n-variants *(assumed; the VM probes cover the
	 * n-variants only)*. */
	{"getsockname", k_ngetsockname}, {"getpeername", k_ngetpeername},
	{0, 0},
};