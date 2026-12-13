/* aixlibc: the ntoa family — address-to-string converters
 * (missing-exports plan, Task 5 / wave 4).
 *
 * Who imports the family (usage analysis §2 #63-67): kdb_64 imports
 * iso_ntoa, link_ntoa and inet_ntop6_zone from libc.a(shr_64.o) —
 * the kernel debugger's address display. The open sysroot headers do
 * not carry the names; the prototypes are hand-declared to AIX 7.2's
 * arpa/inet.h (inet_ntop6_zone), net/if_dl.h (sockaddr_dl) and
 * netiso/iso.h (iso_ntoa, iso_addr) — private reference; names,
 * signatures and struct layouts are interface facts.
 *
 * inet_ntop6_zone — mapping measured from IBM's implementation (read
 * from the disassembly of private/vm-ref/libc.a(shr_64.o) — interface
 * facts only): it calls inet_ntop with af=24 — AIX's AF_INET6, which
 * the build sysroot's sys/socket.h confirms — on
 * the address at argument+8, then — when the u32 at argument+24 is
 * nonzero — snprintf's "%" + that value with the format "%%%u" (the
 * format string and the size-12 buffer measured in the module) and
 * strncat's the result onto the address text. The AIX sockaddr_in6
 * layout (build sysroot's netinet/in.h) confirms the offsets: +8 =
 * sin6_addr, +24 = sin6_scope_id. Our implementation wraps musl's
 * inet_ntop (the same engine family AIX uses) and reproduces the
 * composition; the zero-zone path is a plain inet_ntop.
 *
 * link_ntoa / iso_ntoa — *(assumed)*: IBM's formatters (link_ntoa_r /
 * iso_ntoa_r) dispatch through a function table that is not
 * reconstructable from the module, so the exact output form is
 * unrecorded. Ours, pinned by tests/aixemu/progs/m3wave4.c:
 * - link_ntoa: the link address = sdl_data after the interface name
 *   (sdl_nlen bytes — IBM's formatter reads sdl+5 = sdl_nlen and
 *   formats from data+nlen), as colon-separated lowercase hex
 *   ("00:11:22:33:44:55"; ':' is the separator IBM's formatter
 *   stores). The family byte is ignored (the format carries no
 *   family-dependent branch we could measure). An empty address (alen
 *   0) gives "". The read is bounded by the declared 128-byte
 *   sdl_data workspace (AIX's minimum; longer addresses truncate).
 *   The returned buffer is static — the classic non-reentrant ntoa
 *   convention (IBM's link_ntoa likewise formats into one buffer).
 * - iso_ntoa: the opaque address bytes (isoa_len of isoa_genaddr,
 *   capped at the 20-byte field) as contiguous lowercase hex
 *   ("0102abcd"); isoa_len 0 gives "". Static buffer, same
 *   convention. NULL input gives NULL for both.
 */
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

/* Hand-declared per AIX 7.2 <arpa/inet.h> / <net/if_dl.h> /
 * <netiso/iso.h> (private reference; see header). */
struct sockaddr_dl {
	unsigned char sdl_len;
	unsigned char sdl_family;
	unsigned short sdl_index;
	unsigned char sdl_type;
	unsigned char sdl_nlen; /* interface name length */
	unsigned char sdl_alen; /* link level address length */
	unsigned char sdl_slen; /* link layer selector length */
	char sdl_data[128];     /* name, then link address (AIX min: 120) */
};
struct iso_addr {
	unsigned char isoa_len;
	char isoa_genaddr[20];
};

char *iso_ntoa(struct iso_addr *);
char *link_ntoa(const struct sockaddr_dl *);
const char *inet_ntop6_zone(const void *, char *, size_t);

const char *inet_ntop6_zone(const void *addr, char *buf, size_t size)
{
	if (!addr || !buf || size == 0) {
		errno = EINVAL;
		return 0;
	}
	const struct sockaddr_in6 *sa = addr;
	char tmp[INET6_ADDRSTRLEN];
	if (!inet_ntop(AF_INET6, &sa->sin6_addr, tmp, sizeof tmp))
		return 0; /* errno from inet_ntop */
	if (sa->sin6_scope_id == 0)
		return inet_ntop(AF_INET6, &sa->sin6_addr, buf, size);
	/* the zone path: address text + "%" + the scope id, decimal
	 * (IBM's "%%%u" composition — header). */
	int n = snprintf(buf, size, "%s%%%u", tmp, sa->sin6_scope_id);
	if (n < 0 || (size_t)n >= size) {
		errno = ENOSPC; /* musl's inet_ntop truncation errno */
		return 0;
	}
	return buf;
}

static const char af_hex[] = "0123456789abcdef";

char *link_ntoa(const struct sockaddr_dl *sdl)
{
	if (!sdl)
		return 0;
	static char buf[3 * 128 + 8];
	const unsigned char *ll = (const unsigned char *)sdl->sdl_data + sdl->sdl_nlen;
	unsigned n = sdl->sdl_alen;
	if (sdl->sdl_nlen + n > sizeof sdl->sdl_data)
		n = sdl->sdl_nlen < sizeof sdl->sdl_data
		    ? (unsigned)sizeof sdl->sdl_data - sdl->sdl_nlen
		    : 0;
	char *w = buf;
	for (unsigned i = 0; i < n; i++) {
		*w++ = af_hex[ll[i] >> 4];
		*w++ = af_hex[ll[i] & 15];
		if (i + 1 < n)
			*w++ = ':';
	}
	*w = 0;
	return buf;
}

char *iso_ntoa(struct iso_addr *iso)
{
	if (!iso)
		return 0;
	static char buf[2 * 20 + 1];
	unsigned n = iso->isoa_len;
	if (n > sizeof iso->isoa_genaddr)
		n = sizeof iso->isoa_genaddr;
	char *w = buf;
	for (unsigned i = 0; i < n; i++) {
		*w++ = af_hex[(unsigned char)iso->isoa_genaddr[i] >> 4];
		*w++ = af_hex[(unsigned char)iso->isoa_genaddr[i] & 15];
	}
	*w = 0;
	return buf;
}
