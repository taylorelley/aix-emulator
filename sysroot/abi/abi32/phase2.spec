# abi32/phase2.spec - 32-bit sizes of the Phase-2 structs (docs/abi/phase2.md,
# "32-bit note"). Record only: tools/check.sh does not scan abi32/, so this is
# not a gate. The 32-bit open headers are owned by the M5 work.
# Measured with the 32-bit target against the AIX reference headers:
#   python3 -I tools/abicheck.py sysroot/abi/abi32/phase2.spec -m32 \
#       --sysroot private/sysroot --expect sysroot/abi/abi32/phase2.facts
# (-m32 is the M5 abicheck.py option; it is not on this branch yet.)
include <sys/acct.h>
include <aio.h>
include <ar.h>
include <netinet/ip.h>
include <resolv.h>
include <sys/sem.h>
include <sys/statfs.h>
include <sys/sysinfo.h>
include <net/if.h>
include <net/if_arp.h>
include <net/route.h>
sizeof struct acct
sizeof struct aiocb
sizeof struct ar_hdr
sizeof struct ip_timestamp
sizeof struct __res_state
sizeof struct seminfo
sizeof struct statfs
sizeof struct sysinfo
sizeof struct ifaddr
sizeof struct ifreq
sizeof struct arpreq
sizeof struct rtentry
