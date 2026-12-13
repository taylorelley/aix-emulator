/* ksocket-io: socket kernel-call data-transfer probe (VM verification).
 *
 * Purpose: turn the *(assumed; not yet exercised)* data-transfer socket
 * contracts in docs/abi/aixlibc.md into facts. This probe covers:
 *   _esend, _erecv, _esendto, _enrecvfrom, _esendmsg, _enrecvmsg.
 * (lifecycle is ksocket-basic.c; options/names/shutdown ksocket-opts.c).
 * Each check asserts the BSD-equivalent convention and prints the observed
 * values so deviations are visible.
 *
 * Interface facts used (docs/abi/aixlibc.md, libc/src/aix/kernel.h):
 *  - Kernel calls imported from /unix by name (ksocket.imp), NOT via libc:
 *    _esend~send, _erecv~recv, _esendto~sendto, _enrecvfrom~recvfrom,
 *    _esendmsg~sendmsg, _enrecvmsg~recvmsg. They return -1 and set errno on
 *    failure; the byte-count returns are `long`.
 *  - AIX struct msghdr (sys/socket.h): { void *msg_name; unsigned
 *    msg_namelen; struct iovec *msg_iov; int msg_iovlen; void *msg_control;
 *    unsigned msg_controllen; int msg_flags; }. struct iovec { void
 *    *iov_base; size_t iov_len; }.
 *  - AIX sockaddr_in is 16 bytes (sin_len, sin_family, sin_port, sin_addr,
 *    sin_zero[8]). AF_INET 2, SOCK_STREAM 1 (macros.facts).
 *
 * Setup: a loopback TCP connected pair (server bind/listen/accept1, client
 * connext) - the same lifecycle as ksocket-basic. The accepted socket and
 * the client socket are the two ends of the connection.
 *
 * Never hangs: every receive is preceded by the matching send on the peer
 * end (and is skipped if that send failed), so the data is already in flight / delivered on loopback (delivery
 * completes within milliseconds; a blocking recv would not wait
 * indefinitely). sendmsg/recvmsg carry no control messages, so no ancillary
 * data path is exercised. No kernel threads; all output from main. Output is
 * unbuffered, so if a receive ever did block the last OK line pinpoints it;
 * a `timeout` in the run command is the ultimate backstop.
 *
 * Build (link proves ksocket.imp works with the toolchain):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/ksocket-io.c \
 *       -Wl,-bI:tests/aixemu/progs/ksocket.imp -o /tmp/ksocket-io
 * Run on the AIX VM:
 *   /tmp/ksocket-io
 * Run under aixemu (aixemu/sock.c implements every call used here; where
 * AIX and aixemu legitimately differ, e.g. the connected-TCP sender
 * address of _enrecvfrom, the checks accept both results):
 *   AIXEMU_LIB=build/libc timeout 60 aixemu/aixemu /tmp/ksocket-io
 * Expected on AIX: "OK ksocket-io (...)" and exit 0.
 *
 * Observations to record after the VM run (facts, not docs):
 *  - _esend/_erecv byte counts and whether a short read occurs (TCP stream
 *    fragmentation) for a small loopback write.
 *  - _esendto/_enrecvfrom: byte counts, and the source sockaddr/length that
 *    _enrecvfrom fills in.
 *  - _esendmsg/_enrecvmsg: total byte count across iovec fragments, and any
 *    msg_flags set by _enrecvmsg.
 *  - anything that deviates from the BSD assumption above.
 */
#include <errno.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>

/* Hand-declared kernel calls (asm labels); the names live in ksocket.imp.
 * Signatures mirror libc/src/aix/kernel.h. Distinct C names so they never
 * clash with the libc declarations in <sys/socket.h>. */
int k_socket(int, int, int) __asm__("socket");
int k_bind(int, const void *, unsigned) __asm__("bind");
int k_listen(int, int) __asm__("listen");
int k_connext(int, const void *, unsigned) __asm__("connext");
int k_accept1(int, void *, unsigned *) __asm__("accept1");
int k_ngetsockname(int, void *, unsigned *) __asm__("ngetsockname");
long k_esend(int, const void *, long, int) __asm__("_esend");
long k_erecv(int, void *, long, int) __asm__("_erecv");
long k_esendto(int, const void *, long, int, const void *, unsigned) __asm__("_esendto");
long k_enrecvfrom(int, void *, long, int, void *, unsigned *) __asm__("_enrecvfrom");
long k_esendmsg(int, const void *, int) __asm__("_esendmsg");
long k_enrecvmsg(int, void *, int) __asm__("_enrecvmsg");

static int ncheck, nfail;

static void ck(int ok, const char *fmt, ...)
{
	va_list ap;
	ncheck++;
	if (!ok)
		nfail++;
	fputs(ok ? "OK " : "FAIL ", stdout);
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	putchar('\n');
}

static unsigned fill_loopback(struct sockaddr_in *sa, unsigned short port)
{
	memset(sa, 0, sizeof *sa);
	sa->sin_len = sizeof *sa;
	sa->sin_family = AF_INET;
	sa->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	sa->sin_port = htons(port);
	return sizeof *sa;
}

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);
	struct sockaddr_in srv_addr, peer, from;
	unsigned len;
	int r, e, srv = -1, cli = -1, acc = -1;
	long n;   /* transfer byte counts are long (the _e* returns) */

	/* ---- setup: loopback TCP connected pair (cli <-> acc) ---- */
	srv = k_socket(AF_INET, SOCK_STREAM, 0);
	e = errno;
	if (srv < 0) {
		ck(0, "setup socket(server): fd=%d errno=%d", srv, e);
		goto done;
	}
	{
		unsigned alen = fill_loopback(&srv_addr, 0);
		r = k_bind(srv, &srv_addr, alen);
		e = errno;
		if (r != 0) {
			ck(0, "setup bind: r=%d errno=%d", r, e);
			goto done;
		}
	}
	{
		memset(&peer, 0, sizeof peer);
		len = sizeof peer;
		r = k_ngetsockname(srv, &peer, &len);
		e = errno;
		if (r != 0) {
			ck(0, "setup ngetsockname: r=%d errno=%d", r, e);
			goto done;
		}
		srv_addr = peer; /* server address with the assigned port */
	}
	r = k_listen(srv, 1);
	e = errno;
	if (r != 0) {
		ck(0, "setup listen: r=%d errno=%d", r, e);
		goto done;
	}
	cli = k_socket(AF_INET, SOCK_STREAM, 0);
	e = errno;
	if (cli < 0) {
		ck(0, "setup socket(client): fd=%d errno=%d", cli, e);
		goto done;
	}
	r = k_connext(cli, &srv_addr, sizeof srv_addr);
	e = errno;
	if (r != 0) {
		ck(0, "setup connext: r=%d errno=%d", r, e);
		goto done;
	}
	memset(&peer, 0, sizeof peer);
	len = sizeof peer;
	acc = k_accept1(srv, &peer, &len);
	e = errno;
	if (acc < 0) {
		ck(0, "setup accept1: fd=%d errno=%d", acc, e);
		goto done;
	}

	/* ---- _esend / _erecv: the plain send/recv pair, both directions ---- */
	n = k_esend(cli, "ping", 4, 0);
	e = errno;
	ck(n == 4, "_esend(cli,\"ping\"): r=%ld errno=%d", n, e);
	if (n == 4) {   /* no data sent: the blocking receive would hang */
		char buf[8];
		memset(buf, 0, sizeof buf);
		n = k_erecv(acc, buf, sizeof buf, 0);
		e = errno;
		ck(n == 4 && !memcmp(buf, "ping", 4), "_erecv(acc): r=%ld errno=%d data=%.4s", n, e, buf);
	}
	n = k_esend(acc, "pong", 4, 0);
	e = errno;
	ck(n == 4, "_esend(acc,\"pong\"): r=%ld errno=%d", n, e);
	if (n == 4) {
		char buf[8];
		memset(buf, 0, sizeof buf);
		n = k_erecv(cli, buf, sizeof buf, 0);
		e = errno;
		ck(n == 4 && !memcmp(buf, "pong", 4), "_erecv(cli): r=%ld errno=%d data=%.4s", n, e, buf);
	}

	/* ---- _esendto / _enrecvfrom: addressed send/recv on the pair ---- */
	n = k_esendto(cli, "to!", 3, 0, &srv_addr, sizeof srv_addr);
	e = errno;
	ck(n == 3, "_esendto(cli->srv): r=%ld errno=%d", n, e);
	if (n == 3) {
		char buf[8];
		memset(&from, 0, sizeof from);
		len = sizeof from;
		memset(buf, 0, sizeof buf);
		n = k_enrecvfrom(acc, buf, sizeof buf, 0, &from, &len);
		e = errno;
		/* Connected TCP: AIX leaves from untouched and sets len=0
		 * (docs/abi/aixlibc.md, krecvfrom); aixemu fills the peer
		 * address. POSIX leaves it unspecified, so accept either;
		 * sender-address filling is checked on UDP in krecvfrom. */
		ck(n == 3 && !memcmp(buf, "to!", 3)
		     && ((len == 0 && from.sin_family == 0)
		         || (len == sizeof from && from.sin_family == AF_INET
		             && from.sin_addr.s_addr == htonl(INADDR_LOOPBACK))),
		   "_enrecvfrom(acc): r=%ld errno=%d len=%u data=%.3s from=[%d,0x%08x,%u]",
		   n, e, len, buf, from.sin_family, from.sin_addr.s_addr, ntohs(from.sin_port));
	}

	/* ---- _esendmsg / _enrecvmsg: scatter-gather over iovec ---- */
	{
		char a[4] = { 'A', 'A', 'A', 'A' };
		char b[3] = { 'B', 'B', '!' };
		struct iovec iov[2];
		struct msghdr mh;
		iov[0].iov_base = a;
		iov[0].iov_len = sizeof a;
		iov[1].iov_base = b;
		iov[1].iov_len = sizeof b;
		memset(&mh, 0, sizeof mh);
		mh.msg_iov = iov;
		mh.msg_iovlen = 2;
		n = k_esendmsg(cli, &mh, 0);
		e = errno;
		ck(n == 7, "_esendmsg(cli, 2 iov): r=%ld errno=%d", n, e);
	}
	if (n == 7) {
		char ra[5], rb[5];
		struct iovec riov[2];
		struct msghdr mh;
		memset(ra, 0, sizeof ra);
		memset(rb, 0, sizeof rb);
		riov[0].iov_base = ra;
		riov[0].iov_len = 4;
		riov[1].iov_base = rb;
		riov[1].iov_len = 3;
		memset(&mh, 0, sizeof mh);
		mh.msg_iov = riov;
		mh.msg_iovlen = 2;
		n = k_enrecvmsg(acc, &mh, 0);
		e = errno;
		ck(n == 7 && !memcmp(ra, "AAAA", 4) && !memcmp(rb, "BB!", 3),
		   "_enrecvmsg(acc, 2 iov): r=%ld errno=%d flags=0x%x iov=[%.4s][%.3s]",
		   n, e, mh.msg_flags, ra, rb);
	}

	/* ---- msghdr kernel-layout checks ----
	 * The kernel/qemu msghdr (ppc64) is 56 bytes: msg_iovlen 8 bytes at
	 * +24, msg_controllen 8 bytes at +40, msg_flags (int) at +48. The AIX
	 * struct is 48 bytes: int msg_iovlen at +24, unsigned msg_controllen
	 * at +40, int msg_flags at +44. aixemu converts between the two;
	 * these checks pin the conversion down. A non-zero msg_controllen
	 * round trip is out of scope (SCM_RIGHTS): with an unconverted layout
	 * the kernel reads (controllen<<32)|flags as msg_controllen, and a
	 * large value would exhaust qemu's stack (alloca) rather than fail
	 * cleanly, so the flags copy-back below is the behavioural evidence. */

	/* A. msg_flags copy-back: recvmsg overwrites the kernel's msg_flags
	 * (observed on kernel 6.14: a short UDP read returns the byte count
	 * and sets 0x20, whatever the input was); the caller's AIX msg_flags
	 * (+44) must carry the kernel's value, not the 0x5A5A5A5A input
	 * sentinel. Sentinel-gone is the copy-back evidence. */
	{
		int u1 = k_socket(AF_INET, SOCK_DGRAM, 0);
		int u2 = k_socket(AF_INET, SOCK_DGRAM, 0);
		struct sockaddr_in ua, uaddr;
		struct iovec riov[1];
		struct msghdr mh;
		char rbuf[4];

		if (u1 < 0 || u2 < 0) {
			ck(0, "msghdr flags: socket failed");
		} else {
			unsigned alen = fill_loopback(&ua, 0);
			if (k_bind(u1, &ua, alen) != 0) {
				ck(0, "msghdr flags: bind failed");
			} else {
				memset(&uaddr, 0, sizeof uaddr);
				len = sizeof uaddr;
				if (k_ngetsockname(u1, &uaddr, &len) != 0) {
					ck(0, "msghdr flags: ngetsockname failed");
				} else {
					riov[0].iov_base = rbuf;
					riov[0].iov_len = sizeof rbuf;
					memset(&mh, 0, sizeof mh);
					mh.msg_iov = riov;
					mh.msg_iovlen = 1;
					mh.msg_flags = 0x5A5A5A5A;
					n = k_esendto(u2, "ABCDEFGH", 8, 0, &uaddr, sizeof uaddr);
					e = errno;
					ck(n == 8, "udp sendto setup: r=%ld errno=%d", n, e);
					memset(rbuf, 0, sizeof rbuf);
					if (n > 0) {
						n = k_enrecvmsg(u1, &mh, 0);
						e = errno;
						ck(n >= 4 && !memcmp(rbuf, "ABCD", 4)
						   && mh.msg_flags != 0x5A5A5A5A,
						   "recvmsg short UDP: r=%ld errno=%d flags=0x%08x (sentinel 0x5a5a5a5a must be gone)",
						   n, e, mh.msg_flags);
					}
				}
			}
		}
	}

	/* B. msg_controllen plumbing: a zero-length control buffer with
	 * controllen=0 must survive the conversion on sendmsg and recvmsg
	 * (data exact, caller's msg_controllen still 0 after). */
	{
		struct iovec iov[1];
		struct msghdr mh;
		char zero[8] = { 0 };
		char mbuf[8];

		iov[0].iov_base = "msg!";
		iov[0].iov_len = 4;
		memset(&mh, 0, sizeof mh);
		mh.msg_iov = iov;
		mh.msg_iovlen = 1;
		mh.msg_control = zero;
		mh.msg_controllen = 0;
		n = k_esendmsg(cli, &mh, 0);
		e = errno;
		ck(n == 4, "sendmsg controllen=0: r=%ld errno=%d", n, e);
		if (n <= 0)
			goto done; /* nothing queued: the receive would block */

		memset(mbuf, 0, sizeof mbuf);
		iov[0].iov_base = mbuf;
		iov[0].iov_len = sizeof mbuf;
		memset(&mh, 0, sizeof mh);
		mh.msg_iov = iov;
		mh.msg_iovlen = 1;
		mh.msg_control = zero;
		mh.msg_controllen = 0;
		n = k_enrecvmsg(acc, &mh, 0);
		e = errno;
		ck(n == 4 && !memcmp(mbuf, "msg!", 4) && mh.msg_controllen == 0,
		   "recvmsg controllen=0: r=%ld errno=%d data=%.4s controllen=%u",
		   n, e, mbuf, mh.msg_controllen);
	}

	/* C. _enrecvfrom with a fromlen (4) smaller than the peer address, on
	 * the connected TCP pair. AIX leaves the address alone there: *fromlen
	 * 0, nothing written (docs/abi/aixlibc.md, Sockets). aixemu fills it
	 * from getpeername, following the AIX capacity rule recorded for UDP:
	 * only the first 4 bytes written (sin_len 16, family, port), *fromlen
	 * reports the full 16. Accept either; nothing past 4 bytes may change.
	 * A third outcome — *fromlen unchanged at 4, nothing written — is
	 * *(assumed)*: the in=4 connected-TCP case is unprobed on AIX (the VM
	 * probe is still owed), so accept it too rather than fail either side
	 * on a guess. */
	{
		char fbuf[8];
		struct sockaddr_in tiny;
		unsigned tlen = 4;
		const unsigned char *tb = (const unsigned char *)&tiny;

		memset(&tiny, 0, sizeof tiny);
		memset(fbuf, 0, sizeof fbuf);
		n = k_esend(cli, "cap!", 4, 0);
		e = errno;
		if (n <= 0) {
			ck(0, "_enrecvfrom cap setup: _esend r=%ld errno=%d", n, e);
			goto done;
		}
		n = k_enrecvfrom(acc, fbuf, sizeof fbuf, 0, &tiny, &tlen);
		e = errno;
		ck(n == 4 && !memcmp(fbuf, "cap!", 4) && tiny.sin_addr.s_addr == 0
		     && ((tlen == 0 && tb[0] == 0 && tb[1] == 0)
		         || (tlen == 4 && tb[0] == 0 && tb[1] == 0)
		         || (tlen == sizeof tiny && tb[0] == sizeof tiny
		             && tiny.sin_family == AF_INET)),
		   "_enrecvfrom cap: r=%ld errno=%d len=%u sa=[%u,%u] addr=0x%08x"
		   " (want len 0 or 4 untouched, or 16 with 4 bytes filled)",
		   n, e, tlen, tb[0], tb[1], tiny.sin_addr.s_addr);
	}

done:
	(void)cli;
	(void)acc;
	(void)srv;
	printf("%s ksocket-io (%d/%d checks)\n", nfail ? "FAIL" : "OK",
	       ncheck - nfail, ncheck);
	return nfail ? 1 : 0;
}
