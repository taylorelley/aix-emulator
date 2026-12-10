/* AIX layout (private/sysroot net/if_arp.h): arpreq plus the union it embeds.
 * Field names/types/sizes are the AIX interface facts — no header text
 * (docs/PROVENANCE.md). structfacts.py inserts this at musl's `struct arpreq`
 * in net/if_arp.h.
 *
 * Portable spellings for AIX types this tree gates or lacks (same widths):
 *   - __ulong32_t (32-bit unsigned)  -> unsigned int   (ifType; Task 2)
 *   - u_short      (2 B, _BSD_SOURCE) -> unsigned short (the libc build's
 *     -D_XOPEN_SOURCE=700 does not define u_short; see net/if.h note)
 * struct sockaddr is available here (net/if_arp.h includes sys/socket.h). */

union if_dependent {
	struct	token {
		unsigned short	u_rcf;
		unsigned short	u_seg[8];
	} token;
	struct	x25 {
		unsigned short	u_session_id;
		unsigned short	u_unit;
	} x25;
	struct	fddi {
		unsigned short	u_rcf;
		unsigned short	u_seg[16];
	} fddi;
};

struct arpreq {
	struct	sockaddr	arp_pa;
	struct	sockaddr	arp_ha;
	int			arp_flags;
	unsigned short	at_length;
	union if_dependent ifd;
	unsigned int	ifType;
};
