# phase2.spec — the Phase-2 struct layouts (M7 measurement pass).
#
# These are the AIX 7.2 TL4 SP2 layouts of the structs the M7 assessment
# verified DIFFer between the open sysroot headers and AIX. They are the
# RED->GREEN gate for the struct-fix tasks (Tasks 2/3): measured against the
# AIX reference headers (private/sysroot) they encode AIX truth; measured
# against the current open headers (build/sysroot) they must FAIL until the
# open headers are fixed.
#
# Measure / verify:
#   GREEN (AIX truth):  python3 -I tools/abicheck.py sysroot/abi/phase2.spec \
#                           --sysroot private/sysroot --expect sysroot/abi/phase2.facts
#   open headers:       python3 -I tools/abicheck.py sysroot/abi/phase2.spec \
#                           --sysroot build/sysroot --expect sysroot/abi/phase2.facts
#                       (RED, with DIFFs, before Tasks 2/3; GREEN since)
#
# Only numbers leave the compiler; no header text is copied (docs/PROVENANCE.md).
# Field lists are the AIX (reference) field names; a field that exists only in
# the open header is simply not probed here (it is not AIX truth).

# ---------------------------------------------------------------- acct -----
include <sys/acct.h>
sizeof struct acct
alignof struct acct
offsetof struct acct ac_flag
value sizeof(((struct acct *)0)->ac_flag)
offsetof struct acct ac_stat
value sizeof(((struct acct *)0)->ac_stat)
offsetof struct acct ac_version
value sizeof(((struct acct *)0)->ac_version)
offsetof struct acct ac_len
value sizeof(((struct acct *)0)->ac_len)
offsetof struct acct ac_uid
value sizeof(((struct acct *)0)->ac_uid)
offsetof struct acct ac_gid
value sizeof(((struct acct *)0)->ac_gid)
offsetof struct acct ac_tty
value sizeof(((struct acct *)0)->ac_tty)
offsetof struct acct ac_tty64
value sizeof(((struct acct *)0)->ac_tty64)
offsetof struct acct ac_wlmkey
value sizeof(((struct acct *)0)->ac_wlmkey)
offsetof struct acct ac_btime
value sizeof(((struct acct *)0)->ac_btime)
offsetof struct acct ac_utime
value sizeof(((struct acct *)0)->ac_utime)
offsetof struct acct ac_stime
value sizeof(((struct acct *)0)->ac_stime)
offsetof struct acct ac_etime
value sizeof(((struct acct *)0)->ac_etime)
offsetof struct acct ac_mem
value sizeof(((struct acct *)0)->ac_mem)
offsetof struct acct ac_io
value sizeof(((struct acct *)0)->ac_io)
offsetof struct acct ac_rw
value sizeof(((struct acct *)0)->ac_rw)
offsetof struct acct ac_comm
value sizeof(((struct acct *)0)->ac_comm)
offsetof struct acct ac_ctime
value sizeof(((struct acct *)0)->ac_ctime)
offsetof struct acct ac_ckey
value sizeof(((struct acct *)0)->ac_ckey)
offsetof struct acct reserved
value sizeof(((struct acct *)0)->reserved)

# ---------------------------------------------------------------- aiocb -----
include <aio.h>
sizeof struct aiocb
alignof struct aiocb
offsetof struct aiocb aio_lio_opcode
value sizeof(((struct aiocb *)0)->aio_lio_opcode)
offsetof struct aiocb aio_fildes
value sizeof(((struct aiocb *)0)->aio_fildes)
offsetof struct aiocb aio_word1
value sizeof(((struct aiocb *)0)->aio_word1)
offsetof struct aiocb aio_offset
value sizeof(((struct aiocb *)0)->aio_offset)
offsetof struct aiocb aio_buf
value sizeof(((struct aiocb *)0)->aio_buf)
offsetof struct aiocb aio_return
value sizeof(((struct aiocb *)0)->aio_return)
offsetof struct aiocb aio_errno
value sizeof(((struct aiocb *)0)->aio_errno)
offsetof struct aiocb aio_nbytes
value sizeof(((struct aiocb *)0)->aio_nbytes)
offsetof struct aiocb aio_reqprio
value sizeof(((struct aiocb *)0)->aio_reqprio)
offsetof struct aiocb aio_sigevent
value sizeof(((struct aiocb *)0)->aio_sigevent)
offsetof struct aiocb aio_word2
value sizeof(((struct aiocb *)0)->aio_word2)
offsetof struct aiocb aio_fp
value sizeof(((struct aiocb *)0)->aio_fp)
offsetof struct aiocb aio_handle
value sizeof(((struct aiocb *)0)->aio_handle)
offsetof struct aiocb aio_reserved
value sizeof(((struct aiocb *)0)->aio_reserved)
offsetof struct aiocb aio_sigev_tid
value sizeof(((struct aiocb *)0)->aio_sigev_tid)

# --------------------------------------------------------------- ar_hdr -----
include <ar.h>
sizeof struct ar_hdr
alignof struct ar_hdr
offsetof struct ar_hdr ar_size
value sizeof(((struct ar_hdr *)0)->ar_size)
offsetof struct ar_hdr ar_nxtmem
value sizeof(((struct ar_hdr *)0)->ar_nxtmem)
offsetof struct ar_hdr ar_prvmem
value sizeof(((struct ar_hdr *)0)->ar_prvmem)
offsetof struct ar_hdr ar_date
value sizeof(((struct ar_hdr *)0)->ar_date)
offsetof struct ar_hdr ar_uid
value sizeof(((struct ar_hdr *)0)->ar_uid)
offsetof struct ar_hdr ar_gid
value sizeof(((struct ar_hdr *)0)->ar_gid)
offsetof struct ar_hdr ar_mode
value sizeof(((struct ar_hdr *)0)->ar_mode)
offsetof struct ar_hdr ar_namlen
value sizeof(((struct ar_hdr *)0)->ar_namlen)
offsetof struct ar_hdr _ar_name
value sizeof(((struct ar_hdr *)0)->_ar_name)

# ---------------------------------------------------------- ip_timestamp ---
include <netinet/ip.h>
sizeof struct ip_timestamp
alignof struct ip_timestamp
offsetof struct ip_timestamp ipt_clpof
value sizeof(((struct ip_timestamp *)0)->ipt_clpof)
offsetof struct ip_timestamp ipt_timestamp
value sizeof(((struct ip_timestamp *)0)->ipt_timestamp)
# the ipt_ta sub-struct inside the ipt_timestamp union (in_addr addr + n_long time)
value sizeof(((struct ip_timestamp *)0)->ipt_timestamp.ipt_ta)
value sizeof(((struct ip_timestamp *)0)->ipt_timestamp.ipt_ta[0])
value sizeof(((struct ip_timestamp *)0)->ipt_timestamp.ipt_ta[0].ipt_addr)

# ----------------------------------------------------------- __res_state ---
include <resolv.h>
sizeof struct __res_state
alignof struct __res_state
offsetof struct __res_state retrans
value sizeof(((struct __res_state *)0)->retrans)
offsetof struct __res_state retry
value sizeof(((struct __res_state *)0)->retry)
offsetof struct __res_state options
value sizeof(((struct __res_state *)0)->options)
offsetof struct __res_state nscount
value sizeof(((struct __res_state *)0)->nscount)
offsetof struct __res_state nsaddr_list
value sizeof(((struct __res_state *)0)->nsaddr_list)
offsetof struct __res_state id
value sizeof(((struct __res_state *)0)->id)
offsetof struct __res_state olddefdname
value sizeof(((struct __res_state *)0)->olddefdname)
offsetof struct __res_state dnsrch
value sizeof(((struct __res_state *)0)->dnsrch)
offsetof struct __res_state pfcode
value sizeof(((struct __res_state *)0)->pfcode)
offsetof struct __res_state unused
value sizeof(((struct __res_state *)0)->unused)
offsetof struct __res_state sort_list
value sizeof(((struct __res_state *)0)->sort_list)
offsetof struct __res_state sizeof_defdname
value sizeof(((struct __res_state *)0)->sizeof_defdname)
offsetof struct __res_state defdname
value sizeof(((struct __res_state *)0)->defdname)
offsetof struct __res_state qhook
value sizeof(((struct __res_state *)0)->qhook)
offsetof struct __res_state rhook
value sizeof(((struct __res_state *)0)->rhook)
offsetof struct __res_state res_h_errno
value sizeof(((struct __res_state *)0)->res_h_errno)
offsetof struct __res_state _sock
value sizeof(((struct __res_state *)0)->_sock)
offsetof struct __res_state _flags
value sizeof(((struct __res_state *)0)->_flags)
offsetof struct __res_state _ext
value sizeof(((struct __res_state *)0)->_ext)
offsetof struct __res_state netcd_ttl
value sizeof(((struct __res_state *)0)->netcd_ttl)
offsetof struct __res_state netcd_key
value sizeof(((struct __res_state *)0)->netcd_key)

# --------------------------------------------------------------- seminfo ---
include <sys/sem.h>
sizeof struct seminfo
alignof struct seminfo
offsetof struct seminfo semmni
value sizeof(((struct seminfo *)0)->semmni)
offsetof struct seminfo semmsl
value sizeof(((struct seminfo *)0)->semmsl)
offsetof struct seminfo semopm
value sizeof(((struct seminfo *)0)->semopm)
offsetof struct seminfo semume
value sizeof(((struct seminfo *)0)->semume)
offsetof struct seminfo semusz
value sizeof(((struct seminfo *)0)->semusz)
offsetof struct seminfo semvmx
value sizeof(((struct seminfo *)0)->semvmx)
offsetof struct seminfo semaem
value sizeof(((struct seminfo *)0)->semaem)

# ---------------------------------------------------------------- statfs ----
include <sys/statfs.h>
sizeof struct statfs
alignof struct statfs
offsetof struct statfs f_version
value sizeof(((struct statfs *)0)->f_version)
offsetof struct statfs f_type
value sizeof(((struct statfs *)0)->f_type)
offsetof struct statfs f_bsize
value sizeof(((struct statfs *)0)->f_bsize)
offsetof struct statfs f_blocks
value sizeof(((struct statfs *)0)->f_blocks)
offsetof struct statfs f_bfree
value sizeof(((struct statfs *)0)->f_bfree)
offsetof struct statfs f_bavail
value sizeof(((struct statfs *)0)->f_bavail)
offsetof struct statfs f_files
value sizeof(((struct statfs *)0)->f_files)
offsetof struct statfs f_ffree
value sizeof(((struct statfs *)0)->f_ffree)
offsetof struct statfs f_fsid
value sizeof(((struct statfs *)0)->f_fsid)
offsetof struct statfs f_vfstype
value sizeof(((struct statfs *)0)->f_vfstype)
offsetof struct statfs f_fsize
value sizeof(((struct statfs *)0)->f_fsize)
offsetof struct statfs f_vfsnumber
value sizeof(((struct statfs *)0)->f_vfsnumber)
offsetof struct statfs f_vfsoff
value sizeof(((struct statfs *)0)->f_vfsoff)
offsetof struct statfs f_vfslen
value sizeof(((struct statfs *)0)->f_vfslen)
offsetof struct statfs f_vfsvers
value sizeof(((struct statfs *)0)->f_vfsvers)
offsetof struct statfs f_fname
value sizeof(((struct statfs *)0)->f_fname)
offsetof struct statfs f_fpack
value sizeof(((struct statfs *)0)->f_fpack)
offsetof struct statfs f_name_max
value sizeof(((struct statfs *)0)->f_name_max)

# --------------------------------------------------------------- sysinfo ---
include <sys/sysinfo.h>
sizeof struct sysinfo
alignof struct sysinfo
offsetof struct sysinfo cpu
value sizeof(((struct sysinfo *)0)->cpu)
offsetof struct sysinfo bread
value sizeof(((struct sysinfo *)0)->bread)
offsetof struct sysinfo bwrite
value sizeof(((struct sysinfo *)0)->bwrite)
offsetof struct sysinfo lread
value sizeof(((struct sysinfo *)0)->lread)
offsetof struct sysinfo lwrite
value sizeof(((struct sysinfo *)0)->lwrite)
offsetof struct sysinfo phread
value sizeof(((struct sysinfo *)0)->phread)
offsetof struct sysinfo phwrite
value sizeof(((struct sysinfo *)0)->phwrite)
offsetof struct sysinfo pswitch
value sizeof(((struct sysinfo *)0)->pswitch)
offsetof struct sysinfo syscall
value sizeof(((struct sysinfo *)0)->syscall)
offsetof struct sysinfo sysread
value sizeof(((struct sysinfo *)0)->sysread)
offsetof struct sysinfo syswrite
value sizeof(((struct sysinfo *)0)->syswrite)
offsetof struct sysinfo sysfork
value sizeof(((struct sysinfo *)0)->sysfork)
offsetof struct sysinfo sysexec
value sizeof(((struct sysinfo *)0)->sysexec)
offsetof struct sysinfo runque
value sizeof(((struct sysinfo *)0)->runque)
offsetof struct sysinfo runocc
value sizeof(((struct sysinfo *)0)->runocc)
offsetof struct sysinfo swpque
value sizeof(((struct sysinfo *)0)->swpque)
offsetof struct sysinfo swpocc
value sizeof(((struct sysinfo *)0)->swpocc)
offsetof struct sysinfo iget
value sizeof(((struct sysinfo *)0)->iget)
offsetof struct sysinfo namei
value sizeof(((struct sysinfo *)0)->namei)
offsetof struct sysinfo dirblk
value sizeof(((struct sysinfo *)0)->dirblk)
offsetof struct sysinfo readch
value sizeof(((struct sysinfo *)0)->readch)
offsetof struct sysinfo writech
value sizeof(((struct sysinfo *)0)->writech)
offsetof struct sysinfo rcvint
value sizeof(((struct sysinfo *)0)->rcvint)
offsetof struct sysinfo xmtint
value sizeof(((struct sysinfo *)0)->xmtint)
offsetof struct sysinfo mdmint
value sizeof(((struct sysinfo *)0)->mdmint)
offsetof struct sysinfo ttystat
value sizeof(((struct sysinfo *)0)->ttystat)
offsetof struct sysinfo msg
value sizeof(((struct sysinfo *)0)->msg)
offsetof struct sysinfo sema
value sizeof(((struct sysinfo *)0)->sema)
offsetof struct sysinfo ksched
value sizeof(((struct sysinfo *)0)->ksched)
offsetof struct sysinfo koverf
value sizeof(((struct sysinfo *)0)->koverf)
offsetof struct sysinfo kexit
value sizeof(((struct sysinfo *)0)->kexit)
offsetof struct sysinfo rbread
value sizeof(((struct sysinfo *)0)->rbread)
offsetof struct sysinfo rcread
value sizeof(((struct sysinfo *)0)->rcread)
offsetof struct sysinfo rbwrt
value sizeof(((struct sysinfo *)0)->rbwrt)
offsetof struct sysinfo rcwrt
value sizeof(((struct sysinfo *)0)->rcwrt)
offsetof struct sysinfo devintrs
value sizeof(((struct sysinfo *)0)->devintrs)
offsetof struct sysinfo softintrs
value sizeof(((struct sysinfo *)0)->softintrs)
offsetof struct sysinfo traps
value sizeof(((struct sysinfo *)0)->traps)

# ------------------------------------------------------- ifaddr / ifreq ----
include <net/if.h>
sizeof struct ifaddr
alignof struct ifaddr
offsetof struct ifaddr ifa_addr
value sizeof(((struct ifaddr *)0)->ifa_addr)
offsetof struct ifaddr ifa_dstaddr
value sizeof(((struct ifaddr *)0)->ifa_dstaddr)
offsetof struct ifaddr ifa_netmask
value sizeof(((struct ifaddr *)0)->ifa_netmask)
offsetof struct ifaddr ifa_ifp
value sizeof(((struct ifaddr *)0)->ifa_ifp)
offsetof struct ifaddr ifa_next
value sizeof(((struct ifaddr *)0)->ifa_next)
offsetof struct ifaddr ifa_rtrequest
value sizeof(((struct ifaddr *)0)->ifa_rtrequest)
offsetof struct ifaddr ifa_rt
value sizeof(((struct ifaddr *)0)->ifa_rt)
offsetof struct ifaddr ifa_flags
value sizeof(((struct ifaddr *)0)->ifa_flags)
offsetof struct ifaddr ifa_refcnt
value sizeof(((struct ifaddr *)0)->ifa_refcnt)
offsetof struct ifaddr ifa_origin
value sizeof(((struct ifaddr *)0)->ifa_origin)
offsetof struct ifaddr ifa_created
value sizeof(((struct ifaddr *)0)->ifa_created)
offsetof struct ifaddr ifa_lastupdate
value sizeof(((struct ifaddr *)0)->ifa_lastupdate)

sizeof struct ifreq
alignof struct ifreq
offsetof struct ifreq ifr_name
value sizeof(((struct ifreq *)0)->ifr_name)
offsetof struct ifreq ifr_ifru
value sizeof(((struct ifreq *)0)->ifr_ifru)

# --------------------------------------------------------------- arpreq ----
include <net/if_arp.h>
sizeof struct arpreq
alignof struct arpreq
offsetof struct arpreq arp_pa
value sizeof(((struct arpreq *)0)->arp_pa)
offsetof struct arpreq arp_ha
value sizeof(((struct arpreq *)0)->arp_ha)
offsetof struct arpreq arp_flags
value sizeof(((struct arpreq *)0)->arp_flags)
offsetof struct arpreq at_length
value sizeof(((struct arpreq *)0)->at_length)
offsetof struct arpreq ifd
value sizeof(((struct arpreq *)0)->ifd)
offsetof struct arpreq ifType
value sizeof(((struct arpreq *)0)->ifType)

# --------------------------------------------------------------- rtentry ---
include <net/route.h>
sizeof struct rtentry
alignof struct rtentry
offsetof struct rtentry rt_nodes
value sizeof(((struct rtentry *)0)->rt_nodes)
offsetof struct rtentry rt_gateway
value sizeof(((struct rtentry *)0)->rt_gateway)
offsetof struct rtentry rt_redisctime
value sizeof(((struct rtentry *)0)->rt_redisctime)
offsetof struct rtentry rt_refcnt
value sizeof(((struct rtentry *)0)->rt_refcnt)
offsetof struct rtentry rt_flags
value sizeof(((struct rtentry *)0)->rt_flags)
offsetof struct rtentry rt_ifp
value sizeof(((struct rtentry *)0)->rt_ifp)
offsetof struct rtentry rt_ifa
value sizeof(((struct rtentry *)0)->rt_ifa)
offsetof struct rtentry rt_genmask
value sizeof(((struct rtentry *)0)->rt_genmask)
offsetof struct rtentry rt_llinfo
value sizeof(((struct rtentry *)0)->rt_llinfo)
offsetof struct rtentry rt_rmx
value sizeof(((struct rtentry *)0)->rt_rmx)
offsetof struct rtentry rt_gwroute
value sizeof(((struct rtentry *)0)->rt_gwroute)
offsetof struct rtentry rt_idle
value sizeof(((struct rtentry *)0)->rt_idle)
offsetof struct rtentry ipRouteAge
value sizeof(((struct rtentry *)0)->ipRouteAge)
offsetof struct rtentry rt_proto
value sizeof(((struct rtentry *)0)->rt_proto)
offsetof struct rtentry rt_gidlist
value sizeof(((struct rtentry *)0)->rt_gidlist)
offsetof struct rtentry rt_lock
value sizeof(((struct rtentry *)0)->rt_lock)
offsetof struct rtentry rt_intr
value sizeof(((struct rtentry *)0)->rt_intr)
offsetof struct rtentry rt_duplist
value sizeof(((struct rtentry *)0)->rt_duplist)
offsetof struct rtentry policyinfo
value sizeof(((struct rtentry *)0)->policyinfo)
offsetof struct rtentry rt_timer
value sizeof(((struct rtentry *)0)->rt_timer)
offsetof struct rtentry rt_cost_config
value sizeof(((struct rtentry *)0)->rt_cost_config)
offsetof struct rtentry rt_pmtuisr
value sizeof(((struct rtentry *)0)->rt_pmtuisr)
offsetof struct rtentry rt_ip6expireisr
value sizeof(((struct rtentry *)0)->rt_ip6expireisr)
offsetof struct rtentry rt_ip6sleepword
value sizeof(((struct rtentry *)0)->rt_ip6sleepword)
offsetof struct rtentry rt_weight
value sizeof(((struct rtentry *)0)->rt_weight)
offsetof struct rtentry rt_kcid
value sizeof(((struct rtentry *)0)->rt_kcid)
offsetof struct rtentry rt_preference
value sizeof(((struct rtentry *)0)->rt_preference)

# ---------------------------------------- embedded helper layouts ----------
# The types arpreq and rtentry embed by value (sysroot/include-aix/structs/
# arpreq.h, rtentry.h). The aggregate checks above do not pin their member
# order; these do. Values derived from the open headers, which reproduce the
# AIX member lists; to be re-confirmed against private/sysroot (assumed).
include <net/if_arp.h>
include <net/route.h>
sizeof union if_dependent
offsetof union if_dependent token
value sizeof(((union if_dependent *)0)->token)
offsetof union if_dependent x25
value sizeof(((union if_dependent *)0)->x25)
offsetof union if_dependent fddi
value sizeof(((union if_dependent *)0)->fddi)
offsetof union if_dependent token.u_rcf
value sizeof(((union if_dependent *)0)->token.u_rcf)
offsetof union if_dependent token.u_seg
value sizeof(((union if_dependent *)0)->token.u_seg)
offsetof union if_dependent x25.u_session_id
value sizeof(((union if_dependent *)0)->x25.u_session_id)
offsetof union if_dependent x25.u_unit
value sizeof(((union if_dependent *)0)->x25.u_unit)
offsetof union if_dependent fddi.u_rcf
value sizeof(((union if_dependent *)0)->fddi.u_rcf)
offsetof union if_dependent fddi.u_seg
value sizeof(((union if_dependent *)0)->fddi.u_seg)
sizeof struct radix_node
offsetof struct radix_node rn_mklist
value sizeof(((struct radix_node *)0)->rn_mklist)
offsetof struct radix_node rn_p
value sizeof(((struct radix_node *)0)->rn_p)
offsetof struct radix_node rn_b
value sizeof(((struct radix_node *)0)->rn_b)
offsetof struct radix_node rn_bmask
value sizeof(((struct radix_node *)0)->rn_bmask)
offsetof struct radix_node rn_flags
value sizeof(((struct radix_node *)0)->rn_flags)
offsetof struct radix_node rn_u
value sizeof(((struct radix_node *)0)->rn_u)
offsetof struct radix_node rn_u.rn_leaf.rn_Key
value sizeof(((struct radix_node *)0)->rn_u.rn_leaf.rn_Key)
offsetof struct radix_node rn_u.rn_leaf.rn_Mask
value sizeof(((struct radix_node *)0)->rn_u.rn_leaf.rn_Mask)
offsetof struct radix_node rn_u.rn_leaf.rn_Dupedkey
value sizeof(((struct radix_node *)0)->rn_u.rn_leaf.rn_Dupedkey)
offsetof struct radix_node rn_u.rn_node.rn_Off
value sizeof(((struct radix_node *)0)->rn_u.rn_node.rn_Off)
offsetof struct radix_node rn_u.rn_node.rn_L
value sizeof(((struct radix_node *)0)->rn_u.rn_node.rn_L)
offsetof struct radix_node rn_u.rn_node.rn_R
value sizeof(((struct radix_node *)0)->rn_u.rn_node.rn_R)
sizeof struct rt_metrics_new
offsetof struct rt_metrics_new rmx_locks
value sizeof(((struct rt_metrics_new *)0)->rmx_locks)
offsetof struct rt_metrics_new rmx_mtu
value sizeof(((struct rt_metrics_new *)0)->rmx_mtu)
offsetof struct rt_metrics_new rmx_hopcount
value sizeof(((struct rt_metrics_new *)0)->rmx_hopcount)
offsetof struct rt_metrics_new rmx_expire
value sizeof(((struct rt_metrics_new *)0)->rmx_expire)
offsetof struct rt_metrics_new rmx_recvpipe
value sizeof(((struct rt_metrics_new *)0)->rmx_recvpipe)
offsetof struct rt_metrics_new rmx_sendpipe
value sizeof(((struct rt_metrics_new *)0)->rmx_sendpipe)
offsetof struct rt_metrics_new rmx_ssthresh
value sizeof(((struct rt_metrics_new *)0)->rmx_ssthresh)
offsetof struct rt_metrics_new rmx_rtt
value sizeof(((struct rt_metrics_new *)0)->rmx_rtt)
offsetof struct rt_metrics_new rmx_rttvar
value sizeof(((struct rt_metrics_new *)0)->rmx_rttvar)
offsetof struct rt_metrics_new rmx_pksent
value sizeof(((struct rt_metrics_new *)0)->rmx_pksent)
sizeof struct pmtu_isr
offsetof struct pmtu_isr next
value sizeof(((struct pmtu_isr *)0)->next)
offsetof struct pmtu_isr val
value sizeof(((struct pmtu_isr *)0)->val)
offsetof struct pmtu_isr rtp
value sizeof(((struct pmtu_isr *)0)->rtp)
offsetof struct pmtu_isr operation
value sizeof(((struct pmtu_isr *)0)->operation)
sizeof struct ip6_rtexpire_isr
offsetof struct ip6_rtexpire_isr next
value sizeof(((struct ip6_rtexpire_isr *)0)->next)
offsetof struct ip6_rtexpire_isr count
value sizeof(((struct ip6_rtexpire_isr *)0)->count)
