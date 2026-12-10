/* ksocket-basic: socket kernel-call lifecycle probe (VM verification).
 *
 * Purpose: turn the *(assumed; not yet exercised)* socket contracts in
 * docs/abi/aixlibc.md into facts. This probe covers the lifecycle calls:
 *   socket, socketpair, bind, listen, connext, accept1, ngetsockname.
 * (data transfer lives in ksocket-io.c; options/names/shutdown in
 * ksocket-opts.c). Each check asserts the BSD-equivalent convention and
 * prints the observed values so deviations are visible in the output.
 *
 * Interface facts used (docs/abi/aixlibc.md, libc/src/aix/kernel.h):
 *  - Kernel calls are imported from /unix by name (ksocket.imp), NOT via
 *    libc: connext~connect, accept1~accept, ngetsockname~getsockname.
 *    A kernel call returns -1 and sets errno on failure (the thread's
 *    errno, read here through libc's errno macro).
 *  - AIX sockaddr layout (sysroot sys/socket.h, netinet/in.h): struct
 *    sockaddr_in { u8 sin_len; u8 sin_family; u16 sin_port; struct in_addr
 *    sin_addr; u8 sin_zero[8]; } = 16 bytes. sin_len is set to sizeof(sa)
 *    (BSD convention); the addrlen argument is passed as well.
 *  - Lengths are `unsigned` (AIX socklen_t is unsigned). AF_INET 2,
 *    SOCK_STREAM 1, ECONNREFUSED 79 (sysroot/abi/macros.facts).
 *
 * Never hangs: every operation is synchronous and its preconditions are met
 * before the call. connext to a listening loopback socket completes
 * immediately (the connection lands in the accept queue), so accept1 has a
 * pending connection and never blocks. connext to a bound-but-not-listening
 * port is refused fast (RST). No kernel threads are used, so no worker
 * touches stdio; all output is from main. A `timeout` in the run command is
 * the ultimate backstop.
 *
 * Build (link proves ksocket.imp works with the toolchain):
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/ksocket-basic.c \
 *       -Wl,-bI:tests/aixemu/progs/ksocket.imp -o /tmp/ksocket-basic
 * Run on the AIX VM:
 *   /tmp/ksocket-basic
 * Run under aixemu (VM-only: socket/bind/listen/connext/accept1/
 * ngetsockname are unimplemented there -> ENOSYS; only socketpair exists):
 *   AIXEMU_LIB=build/libc timeout 60 aixemu/aixemu /tmp/ksocket-basic
 * Expected on AIX: "OK ksocket-basic (...)" and exit 0.
 *
 * Observations to record after the VM run (facts, not docs):
 *  - socket/socketpair return values and fd numbering.
 *  - bind/ngetsockname: the sockaddr length convention (returned *len, and
 *    whether sin_len is honoured), the assigned ephemeral port.
 *  - accept1: returned fd, peer sockaddr length/family/address; and the
 *    errno when accept1 is called on a non-listening fd (BSD expects EINVAL).
 *  - connext failure errno on a closed port (BSD expects ECONNREFUSED 79).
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
int k_socketpair(int, int, int, int *) __asm__("socketpair");
int k_bind(int, const void *, unsigned) __asm__("bind");
int k_listen(int, int) __asm__("listen");
int k_connext(int, const void *, unsigned) __asm__("connext");
int k_accept1(int, void *, unsigned *) __asm__("accept1");
int k_ngetsockname(int, void *, unsigned *) __asm__("ngetsockname");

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

/* Fill sa for 127.0.0.1:port (port 0 = ephemeral). Returns the length. */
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
	struct sockaddr_in sa, out, peer;
	unsigned len, alen;
	int r, e, srv, cli, acc;

	/* 1. socketpair(AF_UNIX, SOCK_STREAM): returns 0, fills two fds. */
	{
		int sv[2] = { -1, -1 };
		r = k_socketpair(AF_UNIX, SOCK_STREAM, 0, sv);
		e = errno;
		ck(r == 0 && sv[0] >= 0 && sv[1] >= 0,
		   "socketpair(AF_UNIX,SOCK_STREAM): r=%d errno=%d sv=[%d,%d]", r, e, sv[0], sv[1]);
	}

	/* 2. socket(AF_INET, SOCK_STREAM): a valid fd. */
	srv = k_socket(AF_INET, SOCK_STREAM, 0);
	e = errno;
	ck(srv >= 0, "socket(AF_INET,SOCK_STREAM): fd=%d errno=%d", srv, e);
	if (srv < 0)
		goto done;

	/* 3. bind to 127.0.0.1:0 (ephemeral). */
	alen = fill_loopback(&sa, 0);
	r = k_bind(srv, &sa, alen);
	e = errno;
	ck(r == 0, "bind(127.0.0.1:0, len=%u): r=%d errno=%d", alen, r, e);
	if (r != 0)
		goto done;

	/* 4. ngetsockname reads the assigned address back; the port must be
	 *    non-zero now. This is itself the ngetsockname convention check. */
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
	sa = out; /* bind (:118) does not modify sa, which still holds the
		   * port-0 request; connect to the assigned address instead
		   * (same pattern as the io/opts probes' srv_addr = out). */
	{
		unsigned short srv_port = out.sin_port;

		/* 5. listen with a small backlog. */
		r = k_listen(srv, 1);
		e = errno;
		ck(r == 0, "listen backlog=1: r=%d errno=%d", r, e);
		if (r != 0)
			goto done;

		/* 6. ephemeral client socket. */
		cli = k_socket(AF_INET, SOCK_STREAM, 0);
		e = errno;
		ck(cli >= 0, "socket(client): fd=%d errno=%d", cli, e);
		if (cli < 0)
			goto done;

		/* 7. connext to the listening server completes immediately on
		 *    loopback; the connection lands in the accept queue. */
		r = k_connext(cli, &sa, sizeof sa);
		e = errno;
		ck(r == 0, "connext(client->server %u): r=%d errno=%d", srv_port, r, e);
		if (r != 0)
			goto done;

		/* 8. accept1 has a pending connection ready; it returns a new
		 *    fd and fills the peer (client) address. Never blocks. */
		memset(&peer, 0, sizeof peer);
		len = sizeof peer;
		acc = k_accept1(srv, &peer, &len);
		e = errno;
		ck(acc >= 0 && peer.sin_family == AF_INET
		     && peer.sin_addr.s_addr == htonl(INADDR_LOOPBACK),
		   "accept1: fd=%d errno=%d len=%u family=%d port=%u addr=0x%08x",
		   acc, e, len, peer.sin_family, ntohs(peer.sin_port), peer.sin_addr.s_addr);
		(void)cli;
		(void)acc;
	}

	/* 9. Failure paths on a bound-but-not-listening socket:
	 *    (a) connext to its port is refused fast (BSD expects ECONNREFUSED
	 *    79); (b) accept1 on the non-listening fd fails (BSD expects
	 *    EINVAL). The actual errnos are facts to record. The connect uses a
	 *    fresh, unconnected socket (reusing the already-connected client
	 *    would give EISCONN, not a refusal). */
	{
		int dead = k_socket(AF_INET, SOCK_STREAM, 0);
		int refuser = k_socket(AF_INET, SOCK_STREAM, 0);
		if (dead >= 0 && refuser >= 0) {
			struct sockaddr_in da;
			unsigned dlen = fill_loopback(&da, 0);
			if (k_bind(dead, &da, dlen) == 0) {
				memset(&out, 0, sizeof out);
				len = sizeof out;
				if (k_ngetsockname(dead, &out, &len) == 0) {
					r = k_connext(refuser, &out, len);
					e = errno;
					ck(r == -1,
					   "connext(closed port %u): r=%d errno=%d (BSD ECONNREFUSED=%d)",
					   ntohs(out.sin_port), r, e, ECONNREFUSED);
				} else {
					ck(0, "failure-paths: ngetsockname(dead) failed");
				}
				/* accept1 on the bound-but-not-listening fd. */
				memset(&peer, 0, sizeof peer);
				len = sizeof peer;
				r = k_accept1(dead, &peer, &len);
				e = errno;
				ck(r == -1,
				   "accept1(non-listening): r=%d errno=%d (BSD EINVAL=%d)",
				   r, e, EINVAL);
			} else {
				ck(0, "failure-paths: bind(dead) failed");
			}
		} else {
			ck(0, "failure-paths: socket setup failed");
		}
		(void)dead;
		(void)refuser;
	}

done:
	printf("%s ksocket-basic (%d/%d checks)\n", nfail ? "FAIL" : "OK",
	       ncheck - nfail, ncheck);
	return nfail ? 1 : 0;
}
