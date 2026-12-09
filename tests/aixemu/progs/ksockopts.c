/* ksockopts: getsockopt read-back semantics deep dive (VM probe).
 *
 * Purpose: resolve the open question from ksocket-opts: raw
 * getsockopt(SO_REUSEADDR) after setsockopt(SO_REUSEADDR,1) returned
 * val=4 (== the option NUMBER), and SO_KEEPALIVE returned val=8 (also the
 * option number), while SO_TYPE/SO_ERROR read correctly. This probe tests:
 *   - the read-back of SO_DEBUG(0x1), SO_REUSEADDR(0x4), SO_KEEPALIVE(0x8),
 *     SO_BROADCAST(0x20), SO_REUSEPORT(0x200), SO_RCVBUF(0x1002),
 *     SO_SNDBUF(0x1001) for set values 1 and 0, on TCP and UDP fds, with
 *     raw kernel setsockopt/getsockopt AND with the PUBLIC IBM libc
 *     setsockopt/getsockopt on the same fds (oracle: does the public call
 *     transform the value, or is the option-number read-back kernel
 *     semantics our pass-through dispatcher must reproduce?).
 *   - getsockopt with optlen 0, 2 (smaller than int) and 8 (bigger): what
 *     the kernel writes to the optval/optlen slots and which errno it
 *     returns.
 *   - a behavioural check that setsockopt actually takes effect: two binds
 *     to the same UDP port with and without SO_REUSEADDR, two TCP binds to
 *     the same port with and without SO_REUSEADDR, and with SO_REUSEPORT.
 *   - SO_TYPE/SO_ERROR on a UDP fd (SO_TYPE should report SOCK_DGRAM=2).
 *
 * Never hangs: every operation is synchronous; no I/O waits, no threads.
 * The behavioural binds use port 0 + ngetsockname to learn the assigned
 * port, so no fixed-port collisions with anything else on the VM.
 *
 * Interface facts used (docs/abi/aixlibc.md, libc/src/aix/kernel.h):
 *  - kernel calls from /unix by name (ksocket.imp): socket, bind,
 *    ngetsockname, setsockopt, getsockopt. Option values are `int`,
 *    lengths `unsigned` (AIX socklen_t = __ulong32_t).
 *  - the PUBLIC setsockopt/getsockopt come from IBM libc.a (statically
 *    linked by a plain aix-cc link); they are the oracle.
 *  - option numbers (sys/socket.h): SOL_SOCKET, SO_DEBUG 0x1, SO_REUSEADDR
 *    0x4, SO_KEEPALIVE 0x8, SO_BROADCAST 0x20, SO_REUSEPORT 0x200,
 *    SO_SNDBUF 0x1001, SO_RCVBUF 0x1002, SO_TYPE 0x1008, SO_ERROR 0x1007.
 *
 * Build:
 *   build/aixkit/bin/aix-cc -O1 tests/aixemu/progs/ksockopts.c \
 *       -Wl,-bI:tests/aixemu/progs/ksocket.imp -o /tmp/ksockopts
 * Run on the AIX VM:
 *   /tmp/ksockopts
 * Expected: one FACT line per observation, BEHAV lines for the bind tests,
 * and "OK ksockopts (...)" with exit 0.
 */
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

/* Hand-declared kernel calls (asm labels); names live in ksocket.imp. */
int k_socket(int, int, int) __asm__("socket");
int k_bind(int, const void *, unsigned) __asm__("bind");
int k_ngetsockname(int, void *, unsigned *) __asm__("ngetsockname");
int k_setsockopt(int, int, int, const void *, unsigned) __asm__("setsockopt");
int k_getsockopt(int, int, int, void *, unsigned *) __asm__("getsockopt");

static unsigned fill_loopback(struct sockaddr_in *sa, unsigned short port)
{
	memset(sa, 0, sizeof *sa);
	sa->sin_len = sizeof *sa;
	sa->sin_family = AF_INET;
	sa->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	sa->sin_port = htons(port);
	return sizeof *sa;
}

/* Raw kernel set+get round trip, one option, one fd, one set value. */
static void raw_round(int fd, int opt, int setval, const char *tag)
{
	int v = setval, e;
	unsigned len = sizeof v;
	int r = k_setsockopt(fd, SOL_SOCKET, opt, &v, sizeof v);
	e = errno;
	printf("FACT %s raw-set(%d): r=%d errno=%d\n", tag, setval, r, e);
	v = -12345;
	len = sizeof v;
	r = k_getsockopt(fd, SOL_SOCKET, opt, &v, &len);
	e = errno;
	printf("FACT %s raw-get: r=%d errno=%d len=%u val=%d\n", tag, r, e, len, v);
}

/* Public (IBM libc) set+get round trip on the same fd. */
static void pub_round(int fd, int opt, int setval, const char *tag)
{
	int v = setval, e;
	socklen_t len = sizeof v;
	int r = setsockopt(fd, SOL_SOCKET, opt, &v, sizeof v);
	e = errno;
	printf("FACT %s public-set(%d): r=%d errno=%d\n", tag, setval, r, e);
	v = -12345;
	len = sizeof v;
	r = getsockopt(fd, SOL_SOCKET, opt, &v, &len);
	e = errno;
	printf("FACT %s public-get: r=%d errno=%d len=%u val=%d\n", tag, r, e, len, v);
}

int main(void)
{
	setvbuf(stdout, 0, _IONBF, 0);
	struct sockaddr_in sa;
	unsigned len;
	int r, e;
	int tcp = -1, udp = -1;

	tcp = k_socket(AF_INET, SOCK_STREAM, 0);
	udp = k_socket(AF_INET, SOCK_DGRAM, 0);
	e = errno;
	if (tcp < 0 || udp < 0) {
		printf("FAIL setup sockets: tcp=%d udp=%d errno=%d\n", tcp, udp, e);
		return 1;
	}

	/* ---- read-back matrix: raw vs public, set 1 and 0, TCP and UDP ---- */
	{
		static const struct { int opt; const char *name; } opts[] = {
			{ SO_DEBUG, "SO_DEBUG" },
			{ SO_REUSEADDR, "SO_REUSEADDR" },
			{ SO_KEEPALIVE, "SO_KEEPALIVE" },
			{ SO_BROADCAST, "SO_BROADCAST" },
			{ SO_REUSEPORT, "SO_REUSEPORT" },
		};
		for (unsigned i = 0; i < sizeof opts / sizeof opts[0]; i++) {
			char tag[64];
			snprintf(tag, sizeof tag, "tcp-%s", opts[i].name);
			raw_round(tcp, opts[i].opt, 1, tag);
			/* public set on the same fd, then both readers */
			{
				int v = 1;
				int rr = k_setsockopt(tcp, SOL_SOCKET, opts[i].opt, &v, sizeof v);
				e = errno;
				printf("FACT %s raw-set(1)-again: r=%d errno=%d\n", tag, rr, e);
			}
			pub_round(tcp, opts[i].opt, 1, tag);
			/* raw reader after a public set (cross-check) */
			{
				int v = -12345;
				unsigned rl = sizeof v;
				int rr = k_getsockopt(tcp, SOL_SOCKET, opts[i].opt, &v, &rl);
				e = errno;
				printf("FACT %s raw-get-after-public-set: r=%d errno=%d len=%u val=%d\n",
				       tag, rr, e, rl, v);
			}
			raw_round(tcp, opts[i].opt, 0, tag);
		}
		/* UDP fd: same matrix, abbreviated (set 1 raw + public set/get). */
		for (unsigned i = 0; i < sizeof opts / sizeof opts[0]; i++) {
			char tag[64];
			snprintf(tag, sizeof tag, "udp-%s", opts[i].name);
			raw_round(udp, opts[i].opt, 1, tag);
			pub_round(udp, opts[i].opt, 1, tag);
		}
	}

	/* ---- buffer options: default, raw set 8192, public set/get ---- */
	{
		int v = -12345;
		unsigned rl = sizeof v;
		r = k_getsockopt(tcp, SOL_SOCKET, SO_RCVBUF, &v, &rl);
		e = errno;
		printf("FACT tcp-SO_RCVBUF default-get: r=%d errno=%d len=%u val=%d\n", r, e, rl, v);
		v = -12345;
		rl = sizeof v;
		r = k_getsockopt(tcp, SOL_SOCKET, SO_SNDBUF, &v, &rl);
		e = errno;
		printf("FACT tcp-SO_SNDBUF default-get: r=%d errno=%d len=%u val=%d\n", r, e, rl, v);

		v = 8192;
		r = k_setsockopt(tcp, SOL_SOCKET, SO_RCVBUF, &v, sizeof v);
		e = errno;
		printf("FACT tcp-SO_RCVBUF raw-set(8192): r=%d errno=%d\n", r, e);
		v = -12345;
		rl = sizeof v;
		r = k_getsockopt(tcp, SOL_SOCKET, SO_RCVBUF, &v, &rl);
		e = errno;
		printf("FACT tcp-SO_RCVBUF raw-get-after-raw-set: r=%d errno=%d len=%u val=%d\n", r, e, rl, v);

		v = 8192;
		r = k_setsockopt(tcp, SOL_SOCKET, SO_SNDBUF, &v, sizeof v);
		e = errno;
		printf("FACT tcp-SO_SNDBUF raw-set(8192): r=%d errno=%d\n", r, e);
		v = -12345;
		rl = sizeof v;
		r = k_getsockopt(tcp, SOL_SOCKET, SO_SNDBUF, &v, &rl);
		e = errno;
		printf("FACT tcp-SO_SNDBUF raw-get-after-raw-set: r=%d errno=%d len=%u val=%d\n", r, e, rl, v);

		/* public reader on the same fd (did the raw set stick?). */
		{
			socklen_t pl = sizeof v;
			v = -12345;
			pl = sizeof v;
			r = getsockopt(tcp, SOL_SOCKET, SO_RCVBUF, &v, &pl);
			e = errno;
			printf("FACT tcp-SO_RCVBUF public-get-after-raw-set: r=%d errno=%d len=%u val=%d\n", r, e, pl, v);
			v = 16384;
			pl = sizeof v;
			r = setsockopt(tcp, SOL_SOCKET, SO_SNDBUF, &v, pl);
			e = errno;
			printf("FACT tcp-SO_SNDBUF public-set(16384): r=%d errno=%d\n", r, e);
			v = -12345;
			pl = sizeof v;
			r = getsockopt(tcp, SOL_SOCKET, SO_SNDBUF, &v, &pl);
			e = errno;
			printf("FACT tcp-SO_SNDBUF public-get-after-public-set: r=%d errno=%d len=%u val=%d\n", r, e, pl, v);
			/* raw reader after the public set */
			v = -12345;
			rl = sizeof v;
			r = k_getsockopt(tcp, SOL_SOCKET, SO_SNDBUF, &v, &rl);
			e = errno;
			printf("FACT tcp-SO_SNDBUF raw-get-after-public-set: r=%d errno=%d len=%u val=%d\n", r, e, rl, v);
		}
		/* UDP buffer options too. */
		{
			int v2 = 8192;
			unsigned rl2 = sizeof v2;
			r = k_setsockopt(udp, SOL_SOCKET, SO_RCVBUF, &v2, sizeof v2);
			e = errno;
			printf("FACT udp-SO_RCVBUF raw-set(8192): r=%d errno=%d\n", r, e);
			v2 = -12345;
			rl2 = sizeof v2;
			r = k_getsockopt(udp, SOL_SOCKET, SO_RCVBUF, &v2, &rl2);
			e = errno;
			printf("FACT udp-SO_RCVBUF raw-get: r=%d errno=%d len=%u val=%d\n", r, e, rl2, v2);
		}
	}

	/* ---- optlen variations on SO_REUSEADDR (TCP fd, set to 1 first) ---- */
	{
		int v = 1;
		k_setsockopt(tcp, SOL_SOCKET, SO_REUSEADDR, &v, sizeof v);
		{
			int gv = -12345;
			unsigned gl = 0;
			r = k_getsockopt(tcp, SOL_SOCKET, SO_REUSEADDR, &gv, &gl);
			e = errno;
			printf("FACT optlen-0: r=%d errno=%d len=%u val=%d\n", r, e, gl, gv);
		}
		{
			int gv = -12345;
			unsigned gl = 2;   /* smaller than int */
			r = k_getsockopt(tcp, SOL_SOCKET, SO_REUSEADDR, &gv, &gl);
			e = errno;
			printf("FACT optlen-2: r=%d errno=%d len=%u val=%d\n", r, e, gl, gv);
		}
		{
			int gv = -12345;
			unsigned gl = 8;   /* bigger than int */
			r = k_getsockopt(tcp, SOL_SOCKET, SO_REUSEADDR, &gv, &gl);
			e = errno;
			printf("FACT optlen-8: r=%d errno=%d len=%u val=%d\n", r, e, gl, gv);
		}
	}

	/* ---- set-VALUE matrix: does get return the option number whenever
	 * the option is on, or echo the stored value? SO_DEBUG (number 1)
	 * discriminates: set(2) -> get 1 means "on => option number"; get 2
	 * means "echo". Also REUSEADDR/KEEPALIVE set(2) for confirmation. */
	{
		static const struct { int opt; const char *name; } sopts[] = {
			{ SO_DEBUG, "SO_DEBUG" },
			{ SO_REUSEADDR, "SO_REUSEADDR" },
			{ SO_KEEPALIVE, "SO_KEEPALIVE" },
		};
		for (unsigned i = 0; i < sizeof sopts / sizeof sopts[0]; i++) {
			int v = 2;
			int gv = -12345;
			unsigned gl = sizeof gv;
			char tag[64];
			r = k_setsockopt(tcp, SOL_SOCKET, sopts[i].opt, &v, sizeof v);
			e = errno;
			snprintf(tag, sizeof tag, "tcp-%s set(2)", sopts[i].name);
			printf("FACT %s: r=%d errno=%d\n", tag, r, e);
			r = k_getsockopt(tcp, SOL_SOCKET, sopts[i].opt, &gv, &gl);
			e = errno;
			printf("FACT %s get: r=%d errno=%d len=%u val=%d\n", tag, r, e, gl, gv);
			/* restore to 0 so later sections see a clean state */
			v = 0;
			k_setsockopt(tcp, SOL_SOCKET, sopts[i].opt, &v, sizeof v);
		}
	}

	/* ---- SO_TYPE / SO_ERROR on the UDP fd ---- */
	{
		int v = -12345;
		unsigned rl = sizeof v;
		r = k_getsockopt(udp, SOL_SOCKET, SO_TYPE, &v, &rl);
		e = errno;
		printf("FACT udp-SO_TYPE: r=%d errno=%d len=%u val=%d (SOCK_DGRAM=%d)\n", r, e, rl, v, SOCK_DGRAM);
		v = -12345;
		rl = sizeof v;
		r = k_getsockopt(udp, SOL_SOCKET, SO_ERROR, &v, &rl);
		e = errno;
		printf("FACT udp-SO_ERROR: r=%d errno=%d len=%u val=%d\n", r, e, rl, v);
	}

	/* ---- behavioural: does SO_REUSEADDR actually take effect? ---- */
	/* UDP: bind u1 to an ephemeral port, then bind u2 to the same port. */
	{
		int u1 = k_socket(AF_INET, SOCK_DGRAM, 0);
		int u2 = k_socket(AF_INET, SOCK_DGRAM, 0);
		unsigned alen = fill_loopback(&sa, 0);
		r = k_bind(u1, &sa, alen);
		e = errno;
		printf("BEHAV udp-bind1(without-reuseaddr): r=%d errno=%d\n", r, e);
		if (r == 0) {
			struct sockaddr_in bound;
			memset(&bound, 0, sizeof bound);
			len = sizeof bound;
			r = k_ngetsockname(u1, &bound, &len);
			e = errno;
			if (r == 0) {
				r = k_bind(u2, &bound, sizeof bound);
				e = errno;
				printf("BEHAV udp-bind2-same-port(without-reuseaddr): r=%d errno=%d\n", r, e);
				/* now with SO_REUSEADDR on both */
				{
					int u3 = k_socket(AF_INET, SOCK_DGRAM, 0);
					int u4 = k_socket(AF_INET, SOCK_DGRAM, 0);
					int one = 1;
					k_setsockopt(u3, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
					k_setsockopt(u4, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
					r = k_bind(u3, &bound, sizeof bound);
					e = errno;
					printf("BEHAV udp-bind3-same-port(both-reuseaddr): r=%d errno=%d\n", r, e);
					if (r == 0) {
						r = k_bind(u4, &bound, sizeof bound);
						e = errno;
						printf("BEHAV udp-bind4-same-port(both-reuseaddr): r=%d errno=%d\n", r, e);
					}
					/* SO_REUSEPORT variant */
					{
						int u5 = k_socket(AF_INET, SOCK_DGRAM, 0);
						int u6 = k_socket(AF_INET, SOCK_DGRAM, 0);
						int rr3 = k_setsockopt(u5, SOL_SOCKET, SO_REUSEPORT, &one, sizeof one);
						int rr4 = k_setsockopt(u6, SOL_SOCKET, SO_REUSEPORT, &one, sizeof one);
						e = errno;
						printf("BEHAV udp-setreuseport: r5=%d r6=%d errno=%d\n", rr3, rr4, e);
						r = k_bind(u5, &bound, sizeof bound);
						e = errno;
						printf("BEHAV udp-bind5-same-port(reuseport): r=%d errno=%d\n", r, e);
						if (r == 0) {
							r = k_bind(u6, &bound, sizeof bound);
							e = errno;
							printf("BEHAV udp-bind6-same-port(reuseport): r=%d errno=%d\n", r, e);
						}
					}
				}
			}
		}
	}
	/* TCP: two listeners on the same port, without / with SO_REUSEADDR. */
	{
		int t1 = k_socket(AF_INET, SOCK_STREAM, 0);
		int t2 = k_socket(AF_INET, SOCK_STREAM, 0);
		unsigned alen = fill_loopback(&sa, 0);
		r = k_bind(t1, &sa, alen);
		e = errno;
		printf("BEHAV tcp-bind1(without-reuseaddr): r=%d errno=%d\n", r, e);
		if (r == 0) {
			struct sockaddr_in bound;
			memset(&bound, 0, sizeof bound);
			len = sizeof bound;
			r = k_ngetsockname(t1, &bound, &len);
			e = errno;
			if (r == 0) {
				r = k_bind(t2, &bound, sizeof bound);
				e = errno;
				printf("BEHAV tcp-bind2-same-port(without-reuseaddr): r=%d errno=%d\n", r, e);
				{
					int t3 = k_socket(AF_INET, SOCK_STREAM, 0);
					int t4 = k_socket(AF_INET, SOCK_STREAM, 0);
					int one = 1;
					k_setsockopt(t3, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
					k_setsockopt(t4, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
					r = k_bind(t3, &bound, sizeof bound);
					e = errno;
					printf("BEHAV tcp-bind3-same-port(both-reuseaddr): r=%d errno=%d\n", r, e);
					if (r == 0) {
						r = k_bind(t4, &bound, sizeof bound);
						e = errno;
						printf("BEHAV tcp-bind4-same-port(both-reuseaddr): r=%d errno=%d\n", r, e);
					}
				}
			}
		}
	}

	printf("%s ksockopts (tcp+udp fds; see FACT/BEHAV lines above)\n",
	       (tcp >= 0 && udp >= 0) ? "OK" : "FAIL");
	return (tcp >= 0 && udp >= 0) ? 0 : 1;
}