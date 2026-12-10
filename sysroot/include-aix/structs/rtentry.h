/* AIX layout (private/sysroot net/route.h + net/radix.h): rtentry and the
 * types it embeds by value. Field names/types/sizes are the AIX interface
 * facts — no header text (docs/PROVENANCE.md). structfacts.py inserts this at
 * musl's `struct rtentry` in net/route.h.
 *
 * The AIX-internal types are all defined in PUBLIC AIX reference headers and
 * are self-contained (pointers + scalars), so they are reproduced faithfully
 * rather than stubbed:
 *   - struct radix_node      (net/radix.h, 48 B)  — rt_nodes[2] = 96 B
 *   - struct rt_metrics_new  (net/route.h, 40 B)  — rt_rmx
 *   - struct pmtu_isr        (net/route.h, 32 B)  — rt_pmtuisr
 *   - struct ip6_rtexpire_isr(net/route.h, 16 B)  — rt_ip6expireisr
 * The interface back-pointer / address / gid / policy / mask-list fields are
 * pointers to types this tree does not define (forward-declared below).
 *
 * Portable spellings for AIX types this tree gates or lacks (same widths):
 *   - __ulong32_t (32-bit unsigned)   -> unsigned int   (rt_metrics_new)
 *   - tid_t       (__long64_t, 8 B)   -> unsigned long  (rt_ip6sleepword)
 *   - cid_t       (unsigned short,2B) -> unsigned short (rt_kcid; AIX's own
 *     sys/corralid.h spelling)
 *   - u_long/ushort/u_char (the _BSD_SOURCE-gated BSD types) and caddr_t are
 *     written unsigned long / unsigned short / unsigned char / char * — the
 *     libc build's -D_XOPEN_SOURCE=700 does not define the BSD names (same
 *     widths; see the net/if.h include note). */

struct ifnet;
struct ifaddr;
struct gidstruct;
struct policystruct;
struct radix_mask;
struct rtentry;

struct radix_node {
	struct	radix_mask *rn_mklist;
	struct	radix_node *rn_p;
	short	rn_b;
	char	rn_bmask;
	unsigned char	rn_flags;
	union {
		struct {
			char *	rn_Key;
			char *	rn_Mask;
			struct	radix_node *rn_Dupedkey;
		} rn_leaf;
		struct {
			int	rn_Off;
			struct	radix_node *rn_L;
			struct	radix_node *rn_R;
		} rn_node;
	} rn_u;
};

struct rt_metrics_new {
	unsigned int	rmx_locks;
	unsigned int	rmx_mtu;
	unsigned int	rmx_hopcount;
	unsigned int	rmx_expire;
	unsigned int	rmx_recvpipe;
	unsigned int	rmx_sendpipe;
	unsigned int	rmx_ssthresh;
	unsigned int	rmx_rtt;
	unsigned int	rmx_rttvar;
	unsigned int	rmx_pksent;
};

struct pmtu_isr {
	struct	pmtu_isr *next;
	int	val;
	struct	rtentry *rtp;
	int	operation;
};

struct ip6_rtexpire_isr {
	struct	ip6_rtexpire_isr *next;
	int	count;
};

struct rtentry {
	struct	radix_node rt_nodes[2];
	struct	sockaddr *rt_gateway;
	short	rt_redisctime;
	unsigned short	rt_refcnt;
	unsigned long	rt_flags;
	struct	ifnet *rt_ifp;
	struct	ifaddr *rt_ifa;
	struct	sockaddr *rt_genmask;
	char *	rt_llinfo;
	struct	rt_metrics_new rt_rmx;
	struct	rtentry *rt_gwroute;
	short	rt_idle;
	int	ipRouteAge;
	char *	rt_proto;
	struct	gidstruct *rt_gidlist;
	long	rt_lock;
	int	rt_intr;
	struct	rtentry *rt_duplist;
	struct	policystruct *policyinfo;
	int	rt_timer;
	int	rt_cost_config;
	struct	pmtu_isr rt_pmtuisr;
	struct	ip6_rtexpire_isr rt_ip6expireisr;
	unsigned long	rt_ip6sleepword;	/* AIX: tid_t */
	int	rt_weight;
	unsigned short	rt_kcid;		/* AIX: cid_t */
	int	rt_preference;
};
