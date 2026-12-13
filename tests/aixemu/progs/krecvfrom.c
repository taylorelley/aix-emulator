/* krecvfrom: _enrecvfrom sender-address contract deep dive (VM probe).
 *
 * Purpose: resolve the open question from ksocket-io: on a connected loopback
 * TCP pair, raw _enrecvfrom(acc, buf, 8, 0, &from, &len) returned r=3 with
 * correct data but *len=0 and from all-zero. This probe tests, black-box:
 *   (a) the PUBLIC IBM libc recvfrom() on the same TCP setup (oracle: does
 *       IBM's own recvfrom fill the sender address for a connected socket?),
 *   (b) argument-layout permutations of the raw kernel call:
 *         P6: (fd, buf, len, flags, from, fromlen)   [layout we assumed]
 *         P5: (fd, buf, len, from, fromlen)          [5-arg, no flags]
 *         PS: (fd, buf, len, flags, fromlen, from)   [out-params swapped]
 *       and in-len variations (0, 4 < sockaddr, 128 > sockaddr, plus the
 *       standard 16), plus from=NULL/fromlen=NULL tolerance,
 *   (c) the same matrix on a SOCK_DGRAM pair (maybe only datagrams fill),
 *   (d) what the public recvfrom does on the UDP setup.
 * Every variant prints the observed (r, errno, *fromlen, from family/port/
 * addr, first bytes of from as hex, received data). Each recv is preceded by
 * a fresh send so every variant sees its own payload and nothing can block:
 * loopback delivery completes in milliseconds, exactly as in ksocket-io.
 *
 * Interface facts used (docs/abi/aixlibc.md, libc/src/aix/kernel.h):
 *  - kernel calls imported from /unix by name (ksocket.imp): socket, bind,
 *    listen, connext, accept1, ngetsockname, _esendto, _enrecvfrom.
 *  - the PUBLIC recvfrom/sendto/setsockopt etc. come from IBM libc.a, which
 *    a plain aix-cc link pulls in statically (verified: printf/getsockname
 *    resolve locally from libc.a); they are the oracle.
 *  - AIX sockaddr_in is 16 bytes; AF_INET 2; SOCK_STREAM 1; SOCK_DGRAM 2.
 *
 * Never hangs: every receive is preceded by the matching send on loopback,
 * and an alarm() watchdog ends the probe if a send failed and its receive
 * blocks. A variant that consumes nothing (P5 fails EAGAIN) would leave its
 * payload queued for the next one, so the P5/PS variants are followed by a
 * drain that prints and discards anything left (NOTE lines): every FACT
 * line then sees only its own payload. No kernel threads; all output from
 * main. Unbuffered output, so a hang would be pinpointed by the last FACT
 * line.
 *
 * Build (ksocket.imp supplies the /unix imports; IBM libc.a links in by
 * default and supplies the public recvfrom oracle):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/krecvfrom.c \
 *       -Wl,-bI:tests/aixemu/progs/ksocket.imp -o /tmp/krecvfrom
 * Run on the AIX VM:
 *   /tmp/krecvfrom
 * Expected: a FACT line per variant, CONCL lines summarising which variants
 * fill the sender address, and "OK krecvfrom (...)" with exit 0.
 */
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/* Hand-declared kernel calls (asm labels); names live in ksocket.imp.
 * Distinct C names so they never clash with libc declarations. The three
 * _enrecvfrom declarations encode the competing argument layouts; the
 * underlying symbol is the same. */
int k_socket(int, int, int) __asm__("socket");
int k_bind(int, const void *, unsigned) __asm__("bind");
int k_listen(int, int) __asm__("listen");
int k_connext(int, const void *, unsigned) __asm__("connext");
int k_accept1(int, void *, unsigned *) __asm__("accept1");
int k_ngetsockname(int, void *, unsigned *) __asm__("ngetsockname");
long k_esend(int, const void *, long, int) __asm__("_esend");
long k_esendto(int, const void *, long, int, const void *, unsigned) __asm__("_esendto");
/* P6: (fd, buf, len, flags, from, fromlen) - the layout libc assumes */
long k_nrf6(int, void *, long, int, void *, unsigned *) __asm__("_enrecvfrom");
/* P5: (fd, buf, len, from, fromlen) - no flags slot */
long k_nrf5(int, void *, long, void *, unsigned *) __asm__("_enrecvfrom");
/* PS: (fd, buf, len, flags, fromlen, from) - out-params swapped */
long k_nrfS(int, void *, long, int, unsigned *, void *) __asm__("_enrecvfrom");

/* The PUBLIC IBM libc recvfrom comes from <sys/socket.h> (IBM libc.a,
 * linked statically by a plain aix-cc link); it is the oracle. */

static int nfail;

static unsigned fill_loopback(struct sockaddr_in *sa, unsigned short port)
{
	memset(sa, 0, sizeof *sa);
	sa->sin_len = sizeof *sa;
	sa->sin_family = AF_INET;
	sa->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	sa->sin_port = htons(port);
	return sizeof *sa;
}

/* Print one observed variant: r, errno, *fromlen, the from struct decoded,
 * its raw first 16 bytes (catches partial fills), and the data received. */
static void fact(const char *tag, long r, int e, unsigned len,
     const struct sockaddr_in *from, const char *buf, long ndata)
{
	char hex[33];
	const unsigned char *p = (const unsigned char *)from;
	for (int i = 0; i < 16; i++)
		snprintf(hex + i * 2, 3, "%02x", p[i]);
	hex[32] = 0;
	printf("FACT %s: r=%ld errno=%d len=%u from=[len=%u fam=%d port=%u "
	       "addr=0x%08x] fromhex=%s data=[%.*s]\n",
	       tag, r, e, len, from->sin_len, from->sin_family,
	       ntohs(from->sin_port), from->sin_addr.s_addr, hex,
	       (int)(ndata > 0 ? ndata : 0), buf);
}

/* One raw P6 variant: receive with the 6-arg layout, print the fact.
 * inlen is the *fromlen value passed IN; the out-len is whatever the
 * kernel writes. The caller sends the payload first. The from buffer is
 * padded to 160 bytes so a kernel that wrote inlen (up to 128) bytes
 * could not smash the frame. */
static void raw6(int fd, unsigned inlen, const char *tag)
{
	unsigned char fbuf[160] __attribute__((aligned(16)));
	struct sockaddr_in *from = (struct sockaddr_in *)fbuf;
	char buf[64];
	unsigned len = inlen;
	long r;
	int e;

	memset(fbuf, 0, sizeof fbuf);
	memset(buf, 0, sizeof buf);
	r = k_nrf6(fd, buf, sizeof buf, 0, fbuf, &len);
	e = errno;
	fact(tag, r, e, len, from, buf, r > 0 ? r : 0);
}

/* Discard whatever a variant left queued on fd (it consumed nothing), so
 * the next variant receives its own payload. Uses the verified P6 layout
 * with from=NULL/fromlen=NULL. */
static void drain(int fd, const char *tag)
{
	struct pollfd p = { fd, POLLIN, 0 };
	char buf[64];
	while (poll(&p, 1, 0) > 0 && (p.revents & POLLIN)) {
		long n = k_nrf6(fd, buf, sizeof buf, 0, 0, 0);
		if (n <= 0)
			break;
		printf("NOTE %s: drained %ld leftover bytes [%.*s]\n", tag, n, (int)n, buf);
	}
}

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);
	alarm(60);   /* watchdog: a receive whose send failed would block */
	struct sockaddr_in srv_addr, u1_addr, u2_addr, from;
	unsigned len;
	int r, e, srv = -1, cli = -1, acc = -1, u1 = -1, u2 = -1;

	/* ---- TCP loopback pair (cli <-> acc), as in ksocket-io ---- */
	srv = k_socket(AF_INET, SOCK_STREAM, 0);
	e = errno;
	if (srv < 0) {
		printf("FAIL setup socket(server): fd=%d errno=%d\n", srv, e);
		return 1;
	}
	{
		unsigned alen = fill_loopback(&srv_addr, 0);
		r = k_bind(srv, &srv_addr, alen);
		e = errno;
		if (r != 0) {
			printf("FAIL setup bind: r=%d errno=%d\n", r, e);
			return 1;
		}
	}
	memset(&from, 0, sizeof from);
	len = sizeof from;
	r = k_ngetsockname(srv, &from, &len);
	e = errno;
	if (r != 0) {
		printf("FAIL setup ngetsockname: r=%d errno=%d\n", r, e);
		return 1;
	}
	srv_addr = from; /* server address with the assigned port */
	r = k_listen(srv, 1);
	e = errno;
	if (r != 0) {
		printf("FAIL setup listen: r=%d errno=%d\n", r, e);
		return 1;
	}
	cli = k_socket(AF_INET, SOCK_STREAM, 0);
	e = errno;
	if (cli < 0) {
		printf("FAIL setup socket(client): fd=%d errno=%d\n", cli, e);
		return 1;
	}
	r = k_connext(cli, &srv_addr, sizeof srv_addr);
	e = errno;
	if (r != 0) {
		printf("FAIL setup connext: r=%d errno=%d\n", r, e);
		return 1;
	}
	memset(&from, 0, sizeof from);
	len = sizeof from;
	acc = k_accept1(srv, &from, &len);
	e = errno;
	if (acc < 0) {
		printf("FAIL setup accept1: fd=%d errno=%d\n", acc, e);
		return 1;
	}

	/* ---- UDP pair (u1 -> u2), both bound to 127.0.0.1:0 ---- */
	u1 = k_socket(AF_INET, SOCK_DGRAM, 0);
	u2 = k_socket(AF_INET, SOCK_DGRAM, 0);
	e = errno;
	if (u1 < 0 || u2 < 0) {
		printf("FAIL setup udp sockets: u1=%d u2=%d errno=%d\n", u1, u2, e);
		goto tcp_tests;
	}
	{
		unsigned alen = fill_loopback(&u1_addr, 0);
		r = k_bind(u1, &u1_addr, alen);
		e = errno;
		if (r != 0) {
			printf("FAIL setup udp bind(u1): r=%d errno=%d\n", r, e);
			u1 = -1;
		}
	}
	if (u1 >= 0) {
		unsigned alen = fill_loopback(&u2_addr, 0);
		r = k_bind(u2, &u2_addr, alen);
		e = errno;
		if (r != 0) {
			printf("FAIL setup udp bind(u2): r=%d errno=%d\n", r, e);
			u2 = -1;
		}
	}
	if (u1 >= 0 && u2 >= 0) {
		memset(&from, 0, sizeof from);
		len = sizeof from;
		r = k_ngetsockname(u1, &from, &len);
		e = errno;
		if (r != 0) {
			printf("FAIL setup ngetsockname(u1): r=%d errno=%d\n", r, e);
			u1 = -1;
		} else {
			u1_addr = from;
			memset(&from, 0, sizeof from);
			len = sizeof from;
			r = k_ngetsockname(u2, &from, &len);
			e = errno;
			if (r != 0) {
				printf("FAIL setup ngetsockname(u2): r=%d errno=%d\n", r, e);
				u2 = -1;
			} else {
				u2_addr = from;
			}
		}
	}

tcp_tests:
	/* ---- (a)+(d) oracle: PUBLIC IBM libc recvfrom on both setups ---- */
	if (cli >= 0 && acc >= 0) {
		r = (int)k_esend(cli, "TPB1", 4, 0);
		e = errno;
		if (r != 4)
			printf("FAIL setup esend(TPB1): r=%d errno=%d\n", r, e);
		{
			struct sockaddr_in f;
			char buf[16];
			unsigned fl = sizeof f;
			memset(&f, 0, sizeof f);
			memset(buf, 0, sizeof buf);
			r = (int)recvfrom(acc, buf, sizeof buf, 0, (void *)&f, &fl);
			e = errno;
			fact("T0 public-recvfrom(TCP connected)", r, e, fl, &f, buf, r > 0 ? r : 0);
		}
	}
	if (u1 >= 0 && u2 >= 0) {
		r = (int)k_esendto(u1, "UPB1", 4, 0, &u2_addr, sizeof u2_addr);
		e = errno;
		if (r != 4)
			printf("FAIL setup esendto(UPB1): r=%d errno=%d\n", r, e);
		{
			struct sockaddr_in f;
			char buf[16];
			unsigned fl = sizeof f;
			memset(&f, 0, sizeof f);
			memset(buf, 0, sizeof buf);
			r = (int)recvfrom(u2, buf, sizeof buf, 0, (void *)&f, &fl);
			e = errno;
			fact("U0 public-recvfrom(UDP)", r, e, fl, &f, buf, r > 0 ? r : 0);
		}
	}

	/* ---- (b) raw permutations on the TCP pair ---- */
	if (cli >= 0 && acc >= 0) {
		/* P6 layout, standard in-len 16 (the ksocket-io case). */
		r = (int)k_esend(cli, "TRP6", 4, 0);
		e = errno;
		if (r != 4)
			printf("FAIL setup esend(TRP6): r=%d errno=%d\n", r, e);
		raw6(acc, 16, "T1 raw-P6(len-in=16)(TCP)");

		/* P5 layout: (fd, buf, len, from, fromlen). */
		r = (int)k_esend(cli, "TRP5", 4, 0);
		e = errno;
		if (r != 4)
			printf("FAIL setup esend(TRP5): r=%d errno=%d\n", r, e);
		{
			struct sockaddr_in f;
			char buf[16];
			unsigned fl = sizeof f;
			long rr;
			memset(&f, 0, sizeof f);
			memset(buf, 0, sizeof buf);
			rr = k_nrf5(acc, buf, sizeof buf, &f, &fl);
			e = errno;
			fact("T2 raw-P5(fd,buf,len,from,fromlen)(TCP)", rr, e, fl, &f, buf, rr > 0 ? rr : 0);
		}
		drain(acc, "after T2");

		/* PS layout: (fd, buf, len, flags, fromlen, from). */
		r = (int)k_esend(cli, "TRPS", 4, 0);
		e = errno;
		if (r != 4)
			printf("FAIL setup esend(TRPS): r=%d errno=%d\n", r, e);
		{
			struct sockaddr_in f;
			char buf[16];
			unsigned fl = sizeof f;
			long rr;
			memset(&f, 0, sizeof f);
			memset(buf, 0, sizeof buf);
			rr = k_nrfS(acc, buf, sizeof buf, 0, &fl, &f);
			e = errno;
			fact("T3 raw-PS(fd,buf,len,flags,fromlen,from)(TCP)", rr, e, fl, &f, buf, rr > 0 ? rr : 0);
		}
		drain(acc, "after T3");

		/* P6 with in-len 0. */
		r = (int)k_esend(cli, "TRP0", 4, 0);
		e = errno;
		if (r != 4)
			printf("FAIL setup esend(TRP0): r=%d errno=%d\n", r, e);
		raw6(acc, 0, "T4 raw-P6(len-in=0)(TCP)");

		/* P6 with in-len 128 (bigger than sockaddr_in). */
		r = (int)k_esend(cli, "TRP8", 4, 0);
		e = errno;
		if (r != 4)
			printf("FAIL setup esend(TRP8): r=%d errno=%d\n", r, e);
		raw6(acc, 128, "T5 raw-P6(len-in=128)(TCP)");

		/* P6 with from=NULL, fromlen=NULL (POSIX allows NULL). */
		r = (int)k_esend(cli, "TRPN", 4, 0);
		e = errno;
		if (r != 4)
			printf("FAIL setup esend(TRPN): r=%d errno=%d\n", r, e);
		{
			char buf[16];
			long rr;
			memset(buf, 0, sizeof buf);
			rr = k_nrf6(acc, buf, sizeof buf, 0, 0, 0);
			e = errno;
			printf("FACT T6 raw-P6(from=NULL,fromlen=NULL)(TCP): r=%ld errno=%d data=[%.*s]\n",
			       rr, e, (int)(rr > 0 ? rr : 0), buf);
		}

		/* Public recvfrom with from=NULL, fromlen=NULL. */
		r = (int)k_esend(cli, "TPBN", 4, 0);
		e = errno;
		if (r != 4)
			printf("FAIL setup esend(TPBN): r=%d errno=%d\n", r, e);
		{
			char buf[16];
			long rr;
			memset(buf, 0, sizeof buf);
			rr = recvfrom(acc, buf, sizeof buf, 0, 0, 0);
			e = errno;
			printf("FACT T7 public-recvfrom(from=NULL,fromlen=NULL)(TCP): r=%ld errno=%d data=[%.*s]\n",
			       rr, e, (int)(rr > 0 ? rr : 0), buf);
		}
	}

	/* ---- (c) the same raw matrix on the UDP pair ---- */
	if (u1 >= 0 && u2 >= 0) {
		/* P6 on UDP. */
		r = (int)k_esendto(u1, "URP6", 4, 0, &u2_addr, sizeof u2_addr);
		e = errno;
		if (r != 4)
			printf("FAIL setup esendto(URP6): r=%d errno=%d\n", r, e);
		raw6(u2, 16, "U1 raw-P6(len-in=16)(UDP)");

		/* P5 on UDP. */
		r = (int)k_esendto(u1, "URP5", 4, 0, &u2_addr, sizeof u2_addr);
		e = errno;
		if (r != 4)
			printf("FAIL setup esendto(URP5): r=%d errno=%d\n", r, e);
		{
			struct sockaddr_in f;
			char buf[16];
			unsigned fl = sizeof f;
			long rr;
			memset(&f, 0, sizeof f);
			memset(buf, 0, sizeof buf);
			rr = k_nrf5(u2, buf, sizeof buf, &f, &fl);
			e = errno;
			fact("U2 raw-P5(fd,buf,len,from,fromlen)(UDP)", rr, e, fl, &f, buf, rr > 0 ? rr : 0);
		}
		drain(u2, "after U2");

		/* PS on UDP. */
		r = (int)k_esendto(u1, "URPS", 4, 0, &u2_addr, sizeof u2_addr);
		e = errno;
		if (r != 4)
			printf("FAIL setup esendto(URPS): r=%d errno=%d\n", r, e);
		{
			struct sockaddr_in f;
			char buf[16];
			unsigned fl = sizeof f;
			long rr;
			memset(&f, 0, sizeof f);
			memset(buf, 0, sizeof buf);
			rr = k_nrfS(u2, buf, sizeof buf, 0, &fl, &f);
			e = errno;
			fact("U3 raw-PS(fd,buf,len,flags,fromlen,from)(UDP)", rr, e, fl, &f, buf, rr > 0 ? rr : 0);
		}
		drain(u2, "after U3");

		/* P6 on UDP with from=NULL, fromlen=NULL. */
		r = (int)k_esendto(u1, "URPN", 4, 0, &u2_addr, sizeof u2_addr);
		e = errno;
		if (r != 4)
			printf("FAIL setup esendto(URPN): r=%d errno=%d\n", r, e);
		{
			char buf[16];
			long rr;
			memset(buf, 0, sizeof buf);
			rr = k_nrf6(u2, buf, sizeof buf, 0, 0, 0);
			e = errno;
			printf("FACT U4 raw-P6(from=NULL,fromlen=NULL)(UDP): r=%ld errno=%d data=[%.*s]\n",
			       rr, e, (int)(rr > 0 ? rr : 0), buf);
		}

		/* fromlen IN-value matrix on UDP (the type that fills):
		 * in=0, in=128, in=4 (smaller than sockaddr). */
		r = (int)k_esendto(u1, "URP0", 4, 0, &u2_addr, sizeof u2_addr);
		e = errno;
		if (r != 4)
			printf("FAIL setup esendto(URP0): r=%d errno=%d\n", r, e);
		raw6(u2, 0, "U5 raw-P6(len-in=0)(UDP)");

		r = (int)k_esendto(u1, "URP8", 4, 0, &u2_addr, sizeof u2_addr);
		e = errno;
		if (r != 4)
			printf("FAIL setup esendto(URP8): r=%d errno=%d\n", r, e);
		raw6(u2, 128, "U6 raw-P6(len-in=128)(UDP)");

		r = (int)k_esendto(u1, "URP4", 4, 0, &u2_addr, sizeof u2_addr);
		e = errno;
		if (r != 4)
			printf("FAIL setup esendto(URP4): r=%d errno=%d\n", r, e);
		raw6(u2, 4, "U7 raw-P6(len-in=4)(UDP)");

		/* Public recvfrom on UDP with a 4-byte fromlen (same matrix,
		 * oracle side): does IBM libc write the needed length back? */
		r = (int)k_esendto(u1, "UPB4", 4, 0, &u2_addr, sizeof u2_addr);
		e = errno;
		if (r != 4)
			printf("FAIL setup esendto(UPB4): r=%d errno=%d\n", r, e);
		{
			unsigned char fbuf[160] __attribute__((aligned(16)));
			struct sockaddr_in *f = (struct sockaddr_in *)fbuf;
			char buf[16];
			unsigned fl = 4;
			long rr;
			memset(fbuf, 0, sizeof fbuf);
			memset(buf, 0, sizeof buf);
			rr = recvfrom(u2, buf, sizeof buf, 0, (void *)fbuf, &fl);
			e = errno;
			fact("U8 public-recvfrom(len-in=4)(UDP)", rr, e, fl, f, buf, rr > 0 ? rr : 0);
		}
	}

	/* ---- summary ---- */
	printf("%s krecvfrom (setup %s; see FACT lines above for which variants "
	       "filled the sender address)\n",
	       (srv >= 0 && cli >= 0 && acc >= 0) ? "OK" : "FAIL",
	       (u1 >= 0 && u2 >= 0) ? "tcp+udp" : "tcp-only");
	return (srv >= 0 && cli >= 0 && acc >= 0) ? 0 : 1;
}