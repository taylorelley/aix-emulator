/* ksocket-opts: socket kernel-call options/names/shutdown probe (VM
 * verification).
 *
 * Purpose: turn the *(assumed; not yet exercised)* option and name contracts
 * in docs/abi/aixlibc.md into facts. This probe covers:
 *   setsockopt, getsockopt, ngetsockname, ngetpeername, shutdown.
 * (lifecycle is ksocket-basic.c; data transfer ksocket-io.c). Each check
 * asserts the BSD-equivalent convention and prints the observed values.
 *
 * Interface facts used (docs/abi/aixlibc.md, libc/src/aix/kernel.h):
 *  - Kernel calls imported from /unix by name (ksocket.imp), NOT via libc:
 *    setsockopt/getsockopt (same names as BSD), ngetsockname~getsockname,
 *    ngetpeername~getpeername, shutdown (same name as BSD). They return -1
 *    and set errno on failure. Lengths are `unsigned` (AIX socklen_t).
 *  - AIX option numbers (sys/socket.h, macros.facts): SOL_SOCKET 65535,
 *    SO_REUSEADDR 4, SO_KEEPALIVE 8, SO_TYPE 4104, SO_ERROR 4103; option
 *    values are `int`. SHUT_RD 0, SHUT_WR 1, SHUT_RDWR 2.
 *  - AIX sockaddr_in is 16 bytes. AF_INET 2, SOCK_STREAM 1.
 *
 * Never hangs: every operation is synchronous (no I/O waits). setsockopt /
 * getsockopt / ngetsockname / ngetpeername / shutdown do not block. The
 * connected pair is established exactly as in ksocket-basic (connext to a
 * listener completes immediately, accept1 has a pending connection). No
 * kernel threads; all output from main. A `timeout` in the run command is
 * the ultimate backstop.
 *
 * Build (link proves ksocket.imp works with the toolchain):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/ksocket-opts.c \
 *       -Wl,-bI:tests/aixemu/progs/ksocket.imp -o /tmp/ksocket-opts
 * Run on the AIX VM:
 *   /tmp/ksocket-opts
 * Run under aixemu (VM-only: socket/bind/listen/connext/accept1/
 * ngetsockname/setsockopt/getsockopt/ngetpeername are unimplemented there
 * -> ENOSYS; only shutdown exists, and it needs a connected fd the probe
 * cannot build under aixemu):
 *   AIXEMU_LIB=build/libc timeout 60 aixemu/aixemu /tmp/ksocket-opts
 * Expected on AIX: "OK ksocket-opts (...)" and exit 0.
 *
 * Observations to record after the VM run (facts, not docs):
 *  - setsockopt/getsockopt: whether SO_REUSEADDR / SO_KEEPALIVE read back
 *    the value set (BSD expects yes), SO_TYPE and SO_ERROR values, and the
 *    optlen convention (returned *len).
 *  - ngetsockname / ngetpeername: returned sockaddr length, family, address.
 *  - shutdown: return on a connected socket, and the errno on an
 *    unconnected socket (BSD expects ENOTCONN 76).
 *  - anything that deviates from the BSD assumption above.
 */
#include <errno.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

/* Hand-declared kernel calls (asm labels); the names live in ksocket.imp.
 * Signatures mirror libc/src/aix/kernel.h. Distinct C names so they never
 * clash with the libc declarations in <sys/socket.h>. */
int k_socket(int, int, int) __asm__("socket");
int k_bind(int, const void *, unsigned) __asm__("bind");
int k_listen(int, int) __asm__("listen");
int k_connext(int, const void *, unsigned) __asm__("connext");
int k_accept1(int, void *, unsigned *) __asm__("accept1");
int k_ngetsockname(int, void *, unsigned *) __asm__("ngetsockname");
int k_ngetpeername(int, void *, unsigned *) __asm__("ngetpeername");
int k_setsockopt(int, int, int, const void *, unsigned) __asm__("setsockopt");
int k_getsockopt(int, int, int, void *, unsigned *) __asm__("getsockopt");
int k_shutdown(int, int) __asm__("shutdown");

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
	struct sockaddr_in srv_addr, out, peer;
	unsigned len;
	int r, e, srv = -1, cli = -1, acc = -1, one, val;

	/* setsockopt before bind: SO_REUSEADDR (a classic pre-bind option). */
	srv = k_socket(AF_INET, SOCK_STREAM, 0);
	e = errno;
	ck(srv >= 0, "socket(server): fd=%d errno=%d", srv, e);
	if (srv < 0)
		goto done;

	one = 1;
	r = k_setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
	e = errno;
	ck(r == 0, "setsockopt(SO_REUSEADDR,1): r=%d errno=%d", r, e);

	/* getsockopt reads SO_REUSEADDR back. AIX encodes an enabled boolean
	 * option as its option number, not 1 (docs/abi/aixlibc.md, ksockopts). */
	val = -1;
	len = sizeof val;
	r = k_getsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &val, &len);
	e = errno;
	ck(r == 0 && val == SO_REUSEADDR, "getsockopt(SO_REUSEADDR): r=%d errno=%d len=%u val=%d (want %d)",
	   r, e, len, val, SO_REUSEADDR);

	/* SO_TYPE reports the socket type; SO_ERROR reports no pending error. */
	val = -1;
	len = sizeof val;
	r = k_getsockopt(srv, SOL_SOCKET, SO_TYPE, &val, &len);
	e = errno;
	ck(r == 0 && val == SOCK_STREAM, "getsockopt(SO_TYPE): r=%d errno=%d len=%u val=%d (want %d)",
	   r, e, len, val, SOCK_STREAM);

	val = -12345;
	len = sizeof val;
	r = k_getsockopt(srv, SOL_SOCKET, SO_ERROR, &val, &len);
	e = errno;
	ck(r == 0 && val == 0, "getsockopt(SO_ERROR): r=%d errno=%d len=%u val=%d", r, e, len, val);

	/* setsockopt + getsockopt round trip for SO_KEEPALIVE. */
	r = k_setsockopt(srv, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof one);
	e = errno;
	ck(r == 0, "setsockopt(SO_KEEPALIVE,1): r=%d errno=%d", r, e);
	val = -1;
	len = sizeof val;
	r = k_getsockopt(srv, SOL_SOCKET, SO_KEEPALIVE, &val, &len);
	e = errno;
	ck(r == 0 && val == SO_KEEPALIVE, "getsockopt(SO_KEEPALIVE): r=%d errno=%d len=%u val=%d (want %d)",
	   r, e, len, val, SO_KEEPALIVE);

	/* bind + ngetsockname: the bound address reads back in full. */
	{
		unsigned alen = fill_loopback(&srv_addr, 0);
		r = k_bind(srv, &srv_addr, alen);
		e = errno;
		ck(r == 0, "bind(127.0.0.1:0): r=%d errno=%d", r, e);
		if (r != 0)
			goto done;
	}
	memset(&out, 0, sizeof out);
	len = sizeof out;
	r = k_ngetsockname(srv, &out, &len);
	e = errno;
	ck(r == 0 && out.sin_family == AF_INET && len >= sizeof out
	     && out.sin_addr.s_addr == htonl(INADDR_LOOPBACK) && out.sin_port != 0,
	   "ngetsockname(server): r=%d errno=%d len=%u family=%d port=%u addr=0x%08x",
	   r, e, len, out.sin_family, ntohs(out.sin_port), out.sin_addr.s_addr);
	if (r != 0)
		goto done;
	srv_addr = out; /* server address with the assigned port */

	/* connected pair for ngetpeername / shutdown. */
	r = k_listen(srv, 1);
	e = errno;
	if (r != 0) {
		ck(0, "listen: r=%d errno=%d", r, e);
		goto done;
	}
	cli = k_socket(AF_INET, SOCK_STREAM, 0);
	e = errno;
	if (cli < 0) {
		ck(0, "socket(client): fd=%d errno=%d", cli, e);
		goto done;
	}
	r = k_connext(cli, &srv_addr, sizeof srv_addr);
	e = errno;
	if (r != 0) {
		ck(0, "connext: r=%d errno=%d", r, e);
		goto done;
	}
	memset(&peer, 0, sizeof peer);
	len = sizeof peer;
	acc = k_accept1(srv, &peer, &len);
	e = errno;
	if (acc < 0) {
		ck(0, "accept1: fd=%d errno=%d", acc, e);
		goto done;
	}

	/* ngetpeername on the client reports the server address it connected
	 * to (family, loopback address, and the server's port). */
	memset(&out, 0, sizeof out);
	len = sizeof out;
	r = k_ngetpeername(cli, &out, &len);
	e = errno;
	ck(r == 0 && out.sin_family == AF_INET && len >= sizeof out
	     && out.sin_addr.s_addr == htonl(INADDR_LOOPBACK)
	     && ntohs(out.sin_port) == ntohs(srv_addr.sin_port),
	   "ngetpeername(client): r=%d errno=%d len=%u family=%d port=%u addr=0x%08x",
	   r, e, len, out.sin_family, ntohs(out.sin_port), out.sin_addr.s_addr);

	/* shutdown on a connected socket succeeds. */
	r = k_shutdown(cli, SHUT_RDWR);
	e = errno;
	ck(r == 0, "shutdown(client, SHUT_RDWR): r=%d errno=%d", r, e);

	/* Failure path: shutdown on an unconnected socket. BSD expects
	 * ENOTCONN (76); the actual errno is a fact to record. */
	{
		int uc = k_socket(AF_INET, SOCK_STREAM, 0);
		if (uc >= 0) {
			r = k_shutdown(uc, SHUT_RDWR);
			e = errno;
			ck(r == -1, "shutdown(unconnected): r=%d errno=%d (BSD ENOTCONN=%d)",
			   r, e, ENOTCONN);
		} else {
			ck(0, "shutdown(unconnected): socket failed");
		}
		(void)uc;
	}

done:
	(void)cli;
	(void)acc;
	(void)srv;
	printf("%s ksocket-opts (%d/%d checks)\n", nfail ? "FAIL" : "OK",
	       ncheck - nfail, ncheck);
	return nfail ? 1 : 0;
}
