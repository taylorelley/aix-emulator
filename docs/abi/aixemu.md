# aixemu — process and kernel interface facts

Facts needed to run unmodified 64-bit AIX programs, with the user's own IBM
libraries, under `aixemu` (Linux, `qemu-ppc64` user mode). Observed on AIX
7.2 TL4 SP2 (VM) by probing programs, `dbx` and disassembly of `libc.a`, for
interoperability. Only interface facts are recorded; no IBM code.

## Calling convention

AIX 64-bit linkage and Linux ppc64 ELFv1 agree on what matters for calls in
both directions: function descriptors `{entry, TOC, env}`, TOC in r2 (callers
save it at 40(r1) around cross-module calls), args r3–r10, return r3,
non-volatiles r14–r31/f14–f31, LR save at 16(r1). So kernel imports are bound
to descriptors of C functions in the loader.

## Exec context (r18) and kernel data

- r18 points to a context; on AIX it sits at the top of the stack segment.
- `ctx+272` is `errno` (the kernel export `errno`/`_errno`, 8 bytes),
  `ctx+280` is `errnop` (points to `ctx+272`), `ctx+288` points to the
  user-space loader's per-process block (libc reads it as `*(&_errno + 16)`).
- `ctx+24/+32/+40`: argc, argv, envp; `ctx+264`: envp.

## User-space loader block (`ctx+288`)

- `+8`: table of descriptor pointers for loader callbacks called by libc:
  `+0` loads a module (used by `load`/`__loadx`, e.g. locale modules),
  `+80` terminates modules (called by `exit()` via `__modfini64`, r3 = block).
- byte `+21`: block version (4); `+24`: `&crt0_data` (stored by crt0).

## r19 initialisation routine

`usl_exec_init_mods(r18, &__n_pthreads, &__mod_init, malloc hook,
&crt0_data)`; on AIX it calls `__mod_init(4)` then `__mod_init(5)` before
module initialisation.

## Millicode (absolute addresses, entered by `bla` with the caller's TOC)

`___memcmp64` 0xd200, `___strstr64` 0xd600, `___memccpy64` 0xda00,
`___strcmp64` 0xde00, `___bzero64` 0xe800 (8 bytes before `___memset64`
0xe808), `___strlen64` 0xee00, `___memmove64`/`___memcpy64` 0xf400,
`___fill64` 0xfa00, `___strcpy64` 0xfe00; `getmtime_ns` 0x11600,
`thread_cputime_fast` 0x11680; no-ops: 0x8000, 0x8780, 0x8980, 0x8a00.
Page 0 is readable on AIX and libc relies on it (e.g. `*getenv()` before the
NULL test); `time()` reads the word at 0x3608.

## Time

libc computes `(mftb + _system_TB_config[0]) * Xint / Xfrac` ns, when
`_system_configuration.rtc_type` (+96) is 2; `Xint` +116, `Xfrac` +120.

## Kernel calls (selection)

| Call | Contract |
|---|---|
| `kwrite`/`kread(fd, buf, n)` | as write/read |
| `klseek(fd, off, whence, &res)` | 0/-1, new offset stored in `*res` |
| `lseek(fd, off, whence)` | returns the offset |
| `statx(path, buf, len, cmd)`, `fstatx(fd, …)` | `STX_LINK` 1 = lstat; `STX_64X` 0x10 = stat64x layout (st_size at 40) else stat (st_size at 168, int st_ssize at 40); 176 bytes |
| `getdirent(fd, buf, n)` | records `{u64 d_offset, u64 d_ino, u16 d_reclen, u16 d_namlen, d_name}` (8-aligned) |
| `kioctl(fd, 0x5800, …)` | `TXISATTY`: 0 if a terminal (isatty) |
| `getuidx(which)` | `ID_EFFECTIVE` 1, `ID_REAL` 2 |
| `kopen(path, oflag, mode)` | AIX `O_*` values (macros.facts); `AT_FDCWD` is -2 |
| `__libc_sbrk(incr)` | as sbrk (malloc) |
| `kfork()` | fork |
| `kwaitpid(int *status, pid, options, rusage, …)` | `WNOHANG` 1, `WUNTRACED` 2; status encoding as Linux, signal numbers AIX |
| `_sigaction(sig, act, oact)` | `struct sigaction` 48 bytes: handler @0, `sa_mask` @8 (32 bytes), `int sa_flags` @40 |
| `sigprocmask(how, set, oset)` | 64-bit sigset: signal *s* is bit *s*−1 of word 0 |
| `incinterval(id, value, ovalue)` | `itimerstruc_t` {interval @0, value @16}, each {i64 s, i32 ns} |
| `setuidx/setgidx(which, id)` | `ID_EFFECTIVE` 1, `ID_REAL` 2, `ID_SAVED` 4 |
| `socketpair`, `shutdown` | as Linux (ksh93 builds pipes from socket pairs) |
| socket calls | see "Socket kernel calls" below |

## Socket kernel calls

Implemented over Linux syscalls (qemu-ppc64 user mode, powerpc numbers from
the staged musl headers): `socket` `bind` `listen` `connext` `accept1`
`ngetsockname` `ngetpeername` `setsockopt` `getsockopt` `_esend` `_erecv`
`_esendto` `_enrecvfrom` `_esendmsg` `_enrecvmsg`, plus `socketpair`
`shutdown` (earlier) and `getsockname` `getpeername` — libc passes those
two through from the kernel as AIX does; treated as the n-variants
*(assumed; the VM probes cover the n-variants only)*.

- **sockaddr**: AIX is `{u8 sa_len, u8 sa_family, ...}`, Linux
  `{u16 sa_family (big-endian), ...}`; every family is < 256 on both.
  `AF_INET6` differs (AIX 24, Linux 10; macros.facts) and is translated in
  the `socket` domain and in the family byte of input and output
  addresses; `AF_UNSPEC`/`AF_UNIX`/`AF_INET` (0/1/2) are equal; other
  families pass through untranslated.
  Input addresses (bind/connext/sendto/sendmsg `msg_name`) are converted
  into a stack copy — the caller's buffer is not modified; output addresses
  (accept1/ngetsockname/ngetpeername/recvfrom/recvmsg) get the `sa_len`
  byte restored to the actual length (BSD convention; VM probe: len=16
  in/out). Output writes stay within the caller's length (a zero-length
  buffer is not touched). With a buffer smaller than the address,
  accept1/ngetsockname/ngetpeername/`_enrecvmsg` report the full address
  length (Linux semantics) *(assumed: AIX is recorded only for a full-size
  buffer)*; `_enrecvfrom` follows the recorded AIX rule (below).
  Input checks: a NULL address with a nonzero length fails EFAULT; an
  addrlen over 1288 (the AIX `sockaddr_storage` size, from sysroot
  `structs/sockaddr_storage.h`) fails EINVAL *(assumed)*; a longer one is
  cut to 128 bytes, which holds every non-`AF_UNIX` address. An AIX
  `sockaddr_un` is 1025 bytes (`sun_path` 1023); Linux takes a 108-byte
  `sun_path` and rejects an addrlen over 110 with EINVAL, so a longer
  addrlen is cut to 110 when the path fits, and a path over 108 bytes
  fails ENAMETOOLONG *(assumed)* rather than binding a truncated name.
- **msghdr**: the layouts DIFFER. AIX is 48 bytes (msg_iovlen `int` at
  +24, msg_controllen `unsigned` at +40, msg_flags `int` at +44); the
  kernel/qemu struct is 56 bytes (msg_iovlen 8 bytes at +24,
  msg_controllen 8 bytes at +40, msg_flags at +48 — proven by musl's
  `__pad1`/`__pad2` split with sendmsg.c zeroing the pads, and by qemu's
  `target_msghdr`). Passing the AIX struct through would make the kernel
  read `(controllen<<32)|flags` as msg_controllen and write msg_flags 4
  bytes past the struct (observed: SIGSEGV). aixemu converts: it
  zero-extends iovlen/controllen, moves flags +44→+48, and after recvmsg
  copies namelen/controllen/flags back to the AIX offsets. Control
  messages beyond this plumbing are out of scope: SCM_RIGHTS is untested,
  an AIX cmsghdr is 12 bytes vs qemu's 16-byte target_cmsghdr, and qemu
  skips cmsg conversion below 16 bytes.
- `_ensendmsg` and `_erecvmsg` are imported by AIX's libc but are not in
  kernel.h (our libc never binds them); unimplemented — not a gap.
- **options**: option numbers differ at every level; aixemu translates
  each supported option through a table (AIX from macros.facts; Linux
  `SOL_SOCKET` from powerpc64, which differs from generic Linux for
  `SO_RCVLOWAT`..`SO_SNDTIMEO` 16-19; the protocol levels from
  `linux/in.h`, `linux/tcp.h`, `linux/in6.h`). The levels are equal
  (`IPPROTO_IP` 0, `IPPROTO_TCP` 6, `IPPROTO_IPV6` 41) except `SOL_SOCKET`
  (AIX 0xffff, Linux 1).

  | Level | AIX → Linux |
  |---|---|
  | `SOL_SOCKET` | `SO_DEBUG` 1→1, `SO_ACCEPTCONN` 2→30, `SO_REUSEADDR` 4→2, `SO_KEEPALIVE` 8→9, `SO_DONTROUTE` 16→5, `SO_BROADCAST` 32→6, `SO_LINGER` 128→13, `SO_OOBINLINE` 256→10, `SO_REUSEPORT` 512→15, `SO_SNDBUF` 4097→7, `SO_RCVBUF` 4098→8, `SO_SNDLOWAT` 4099→17, `SO_RCVLOWAT` 4100→16, `SO_SNDTIMEO` 4101→19, `SO_RCVTIMEO` 4102→18, `SO_ERROR` 4103→4, `SO_TYPE` 4104→3, `SO_TIMESTAMPNS` 4106→35 |
  | `IPPROTO_IP` | `IP_OPTIONS` 1→4, `IP_HDRINCL` 2→3, `IP_TOS` 3→1, `IP_TTL` 4→2, `IP_MULTICAST_IF` 9→32, `IP_MULTICAST_TTL` 10→33, `IP_MULTICAST_LOOP` 11→34, `IP_ADD_MEMBERSHIP` 12→35, `IP_DROP_MEMBERSHIP` 13→36 |
  | `IPPROTO_TCP` | `TCP_NODELAY` 1→1, `TCP_MAXSEG` 2→2, `TCP_KEEPIDLE` 17→4, `TCP_KEEPINTVL` 18→5, `TCP_KEEPCNT` 19→6 |
  | `IPPROTO_IPV6` | `IPV6_UNICAST_HOPS` 4→16, `IPV6_MULTICAST_IF` 9→17, `IPV6_MULTICAST_HOPS` 10→18, `IPV6_MULTICAST_LOOP` 11→19, `IPV6_JOIN_GROUP` 12→20, `IPV6_LEAVE_GROUP` 13→21, `IPV6_V6ONLY` 37→26, `IPV6_CHECKSUM` 39→7, `IPV6_TCLASS` 43→67, `IPV6_DONTFRAG` 45→62 |

  Any other option at these four levels fails ENOPROTOOPT (AIX 61);
  other levels (e.g. `IPPROTO_UDP`) pass through untranslated
  *(assumed)*. Only options whose value layout is the same on both sides,
  or that aixemu converts, are mapped. Same: `int` values, `struct
  linger` (2×int; typedefs.facts: size 8, align 4), `IP_OPTIONS` (raw
  bytes), `IP_MULTICAST_IF` (`struct in_addr`), `IP_MULTICAST_TTL`/`LOOP`
  (Linux takes the BSD `u_char` or an int), and `struct ip_mreq`/`struct
  ipv6_mreq` (BSD and RFC 3493 layouts, as on Linux *(assumed)*).
  Converted: `SO_RCVTIMEO`/`SO_SNDTIMEO` take a `struct timeval`, which
  DIFFERS at 64-bit: AIX 64-bit is 16 bytes with an `int` `tv_usec` at +8
  and 4 bytes of padding (typedefs.facts size 16, align 8; alltypes.facts
  `suseconds_t` is `int`), Linux ppc64 has a `long` `tv_usec`. At 32-bit
  both are 8 bytes (abi32/alltypes.facts: `time_t` and `suseconds_t` are
  4 bytes; Linux ppc32 likewise), so aixemu passes the value through
  unchanged there. At 64-bit aixemu converts both ways; setsockopt with
  an optlen under 16 fails EINVAL (as Linux does for its own struct)
  *(assumed)*, and getsockopt truncates to the caller's optlen and
  reports what it wrote (16 for a full buffer) *(assumed)* — the AIX
  behaviour for an under-size buffer is unrecorded, and Linux itself
  EINVALs an optlen under 16. A `SO_ERROR` read-back is an errno and is
  translated to the AIX value. Not mapped: the `ip_mreq_source` options
  (AIX order multiaddr, sourceaddr, interface per sysroot
  `structs/ip_mreq_source.h`; Linux puts
  interface second), `IPV6_ADDRFORM` (its value is an address family),
  and the `IP_RECV*`/`IPV6_RECV*`/`IPV6_PKTINFO`-style options, whose data
  arrives as control messages aixemu does not convert (`SO_TIMESTAMPNS`
  is mapped, but its control messages are not converted either).
  `getsockopt` read-backs follow Linux semantics (the set value); the real
  AIX kernel returns the option number for enabled `SOL_SOCKET` boolean
  flags (VM probe: `SO_REUSEADDR` val=4, `SO_KEEPALIVE` val=8). Recorded,
  not emulated.
- **flags**: `MSG_OOB`/`MSG_PEEK`/`MSG_DONTROUTE` (1/2/4) are equal; the
  others differ (AIX → Linux, macros.facts vs musl `sys/socket.h`):
  `MSG_EOR` 8→0x80, `MSG_TRUNC` 16→0x20, `MSG_CTRUNC` 32→0x8,
  `MSG_WAITALL` 64→0x100, `MSG_NOSIGNAL` 256→0x4000, `MSG_WAITFORONE`
  512→0x10000, `MSG_NOERROR` 4096→0x4000 (the Linux bit is shared with
  `MSG_NOSIGNAL`, by direction). aixemu translates input flags on every
  send/recv call and `msg_flags` back after `_enrecvmsg`. Unlisted AIX
  input bits are
  dropped (passing them through would set unrelated Linux flags: 0x800 is
  `MSG_CONFIRM`, 0x8000 `MSG_MORE`); unlisted Linux output bits are
  dropped too.
- **`_enrecvfrom` sender address**: the real AIX kernel did NOT fill it
  (VM probe: `*fromlen` stayed 0), and Linux TCP `recvmsg` does not either
  (`msg_namelen` stays 0; measured on kernel 6.14, both ends of a connected
  pair; UDP is filled by the kernel). aixemu fills it POSIX-style via a
  getpeername fallback when the kernel left it empty. `*fromlen` follows
  the AIX rule recorded for UDP (docs/abi/aixlibc.md, Sockets) on both
  paths: at most the caller's capacity is written, and the reported
  length is the full address length, or 0 when the capacity was 0 (in=0
  → out=0, nothing written; in=4 → partial fill, out=16; in≥16 → out=16).
- **NULL pointers**: a NULL `msghdr` fails EFAULT, as does a NULL address
  with a nonzero length (above); full user-pointer validation is not
  attempted.
- **errno**: failures translate the Linux errno to the AIX value with the
  same mapping as every other kernel call (`kret` → `aix_errno_of`, built
  from the macros.facts header values: ECONNREFUSED 79, ENOTCONN 76,
  EADDRINUSE 67, ETIMEDOUT 78, EALREADY 56, EINPROGRESS 55, ...). VM
  observation on record: connect to a closed loopback port returned errno
  78 (ETIMEDOUT) twice on real AIX, where Linux returns ECONNREFUSED —
  provenance unresolved (genuine AIX TCP behaviour vs qemu artifact); the
  header mapping is kept.

`siginfo_t` (64 bytes): `si_signo` 0, `si_errno` 4, `si_code` 8, `si_pid` 12,
`si_uid` 16, `si_status` 20. AIX signal numbers: sysroot/abi/macros.facts.
