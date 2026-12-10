/* AIX overlay: copy of musl's net/if.h with the Phase-2 kernel-facing struct
 * layouts applied (ifaddr, ifreq — measured in sysroot/abi/phase2.facts,
 * docs/abi/phase2.md). Byte-identical to third_party/musl/include/net/if.h
 * except for the marked changes; macros.facts re-applies the AIX #define
 * values (IFF_MULTICAST, IFNAMSIZ) at build time as usual. Field names,
 * types and sizes are the AIX (reference) interface facts — no header text
 * (docs/PROVENANCE.md). */
#ifndef _NET_IF_H
#define _NET_IF_H

#ifdef __cplusplus
extern "C" {
#endif

#include <features.h>

#define IF_NAMESIZE 16

struct if_nameindex {
	unsigned int if_index;
	char *if_name;
};

unsigned int if_nametoindex (const char *);
char *if_indextoname (unsigned int, char *);
struct if_nameindex *if_nameindex (void);
void if_freenameindex (struct if_nameindex *);




#if defined(_GNU_SOURCE) || defined(_BSD_SOURCE)

#include <sys/socket.h>
/* AIX (Phase-2 ifaddr/ifreq): struct ifaddr embeds struct timeval (ifa_created/
 * ifa_lastupdate); ifreq's union uses uint64_t. The BSD types AIX spells
 * (u_short, caddr_t) are written with portable equivalents here — they are
 * only defined under _BSD_SOURCE/_GNU_SOURCE, which the libc build's
 * -D_XOPEN_SOURCE=700 does not set (same widths: 2 / 8 bytes). */
#include <sys/time.h>
#include <stdint.h>

#define IFF_UP	0x1
#define IFF_BROADCAST 0x2
#define IFF_DEBUG 0x4
#define IFF_LOOPBACK 0x8
#define IFF_POINTOPOINT 0x10
#define IFF_NOTRAILERS 0x20
#define IFF_RUNNING 0x40
#define IFF_NOARP 0x80
#define IFF_PROMISC 0x100
#define IFF_ALLMULTI 0x200
#define IFF_MASTER 0x400
#define IFF_SLAVE 0x800
#define IFF_MULTICAST 0x1000
#define IFF_PORTSEL 0x2000
#define IFF_AUTOMEDIA 0x4000
#define IFF_DYNAMIC 0x8000
#define IFF_LOWER_UP 0x10000
#define IFF_DORMANT 0x20000
#define IFF_ECHO 0x40000
#define IFF_VOLATILE (IFF_LOOPBACK|IFF_POINTOPOINT|IFF_BROADCAST| \
        IFF_ECHO|IFF_MASTER|IFF_SLAVE|IFF_RUNNING|IFF_LOWER_UP|IFF_DORMANT)

/* AIX layout: ifaddr is a chain of heap-allocated address entries. The
 * interface back-pointer (ifa_ifp) and the route link (ifa_rt) are pointers
 * to types this tree does not define, so they are forward-declared (a pointer
 * to an incomplete type needs no definition). musl's embedded-sockaddr form
 * (ifa_addr/ifa_ifu/ifa_ifp/ifa_next, 48 B) is replaced. */
struct ifnet;
struct rtentry;
struct ifaddr {
	struct	sockaddr *ifa_addr;
	struct	sockaddr *ifa_dstaddr;
	struct	sockaddr *ifa_netmask;
	struct	ifnet *ifa_ifp;
	struct	ifaddr *ifa_next;
	void	(*ifa_rtrequest)();
	struct	rtentry *ifa_rt;
	unsigned short	ifa_flags;
	short	ifa_refcnt;
	short	ifa_origin;
	struct timeval ifa_created;
	struct timeval ifa_lastupdate;
};
/* musl's `#define ifa_broadaddr/ifa_dstaddr` (-> ifa_ifu.*) are removed with
 * ifa_ifu. AIX's `#define ifa_broadaddr ifa_dstaddr` alias is deliberately NOT
 * added: musl's ifaddrs.h (restored inside the libc build for getifaddrs.c)
 * defines the same macro for struct ifaddrs, and a later net/if.h definition
 * would win and break getifaddrs.c. ifa_dstaddr is a real field here; no
 * in-tree consumer uses ifa_broadaddr on struct ifaddr. */

struct ifmap {
	unsigned long int mem_start;
	unsigned long int mem_end;
	unsigned short int base_addr;
	unsigned char irq;
	unsigned char dma;
	unsigned char port;
};

#define IFHWADDRLEN	6
#define IFNAMSIZ	IF_NAMESIZE

/* AIX layout: ifr_name is a real member (not a union), and ifr_ifru is the
 * 16-byte AIX union (dominated by struct sockaddr). musl's ifrn_name union
 * wrapper and its Linux-only members (ifru_netmask/ifru_hwaddr/ifru_ivalue/
 * ifru_map/ifru_slave/ifru_newname) are removed. AIX's __ulong32_t (a 32-bit
 * unsigned compiler type) is spelled `unsigned int`, and the BSD u_short/
 * caddr_t with `unsigned short`/`char *` — same widths (see the include note
 * above; Task 2 precedent for resolv.h). */
struct ifreq {
	char	ifr_name[IFNAMSIZ];
	union {
		struct	sockaddr ifru_addr;
		struct	sockaddr ifru_dstaddr;
		struct	sockaddr ifru_broadaddr;
		unsigned int	ifru_flags;
		int	ifru_metric;
		char *	ifru_data;
		unsigned short	ifru_site6;
		unsigned int	ifru_mtu;
		int	ifru_obaudrate;
		uint64_t ifru_baudrate;
		int	ifru_checksum_offload[2];
	} ifr_ifru;
};

/* AIX ifreq accessors. musl-only macros whose ifru_* members are gone are
 * removed: ifr_name (now a real member), ifr_hwaddr, ifr_netmask, ifr_map,
 * ifr_slave, ifr_newname, ifr_ifindex, ifr_bandwidth, ifr_qlen. ifr_ifindex in
 * particular has no AIX equivalent (AIX names interfaces, not indexes); the
 * two libc consumers that used it (if_indextoname.c, if_nametoindex.c) are
 * stubbed in libc/patch-stage.py. */
#define ifr_addr	ifr_ifru.ifru_addr
#define ifr_dstaddr	ifr_ifru.ifru_dstaddr
#define ifr_broadaddr	ifr_ifru.ifru_broadaddr
#define ifr_flags	ifr_ifru.ifru_flags
#define ifr_metric	ifr_ifru.ifru_metric
#define ifr_mtu		ifr_ifru.ifru_mtu
#define ifr_data	ifr_ifru.ifru_data
#define ifr_site6	ifr_ifru.ifru_site6
#define ifr_isno	ifr_ifru.ifru_data
#define ifr_baudrate	ifr_ifru.ifru_baudrate
#define ifr_obaudrate	ifr_ifru.ifru_obaudrate
#define ifr_checksum_offload ifr_ifru.ifru_checksum_offload[1]
#define _IOT_ifreq	_IOT(_IOTS(char),IFNAMSIZ,_IOTS(char),16,0,0)
#define _IOT_ifreq_short _IOT(_IOTS(char),IFNAMSIZ,_IOTS(short),1,0,0)
#define _IOT_ifreq_int	_IOT(_IOTS(char),IFNAMSIZ,_IOTS(int),1,0,0)

struct ifconf {
	int ifc_len;		
	union {
		char *ifcu_buf;
		struct ifreq *ifcu_req;
	} ifc_ifcu;
};

#define ifc_buf		ifc_ifcu.ifcu_buf
#define ifc_req		ifc_ifcu.ifcu_req
#define _IOT_ifconf _IOT(_IOTS(struct ifconf),1,0,0,0,0)

#define __UAPI_DEF_IF_IFCONF                                    0
#define __UAPI_DEF_IF_IFMAP                                     0
#define __UAPI_DEF_IF_IFNAMSIZ                                  0
#define __UAPI_DEF_IF_IFREQ                                     0
#define __UAPI_DEF_IF_NET_DEVICE_FLAGS                          0
#define __UAPI_DEF_IF_NET_DEVICE_FLAGS_LOWER_UP_DORMANT_ECHO    0

#endif

#ifdef __cplusplus
}
#endif

#endif
