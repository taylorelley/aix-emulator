# aixlibc — interface facts for an open-source AIX libc

`libc/` builds `libc.a(shr_64.o)`, `libiconv.a(shr4_64.o)` and
`libpthreads.a(shr_xpg5_64.o)` for 64-bit AIX from musl 1.2.6 (MIT) and
original code. These are the facts it depends on beyond the header layouts
in `sysroot/abi/`. Sources: the private reference (AIX 7.2 TL4 SP2 libraries
and headers, measured or read for interoperability) and behaviour observed
on the AIX VM. No IBM code is reproduced. Measured layouts are in
`libc/abi/aixlibc.facts`.

## Linkage with the kernel

- AIX's libc imports 671 symbols from `/unix` (`libc/unix.imp`); 574 of its
  3,148 exports are those kernel symbols re-exported unchanged (`close`,
  `kill`, `mmap`, `errno`, `environ`, ...).
- Re-exported kernel *functions* carry storage class `SV3264` (system call)
  in the loader section; kernel *data* (`errno`, `environ`,
  `_system_configuration`, ...) is `UA`. A loader treats a `UA` import as data,
  so functions must be imported with the `syscall3264` keyword.
- The kernel's `errno` is the main thread's errno; programs reach it as the
  data symbol `errno` or through `_Errno()`.
- Kernel millicode (`___memmove64` etc.) is called by absolute address
  (`bla`), but programs still import these names from libc at run time and
  the AIX loader requires libc to export them: they are imported from `/unix`
  at their addresses (class `XO`) and re-exported.

## Data programs read directly

| Symbol | Use by compiled code | Layout |
|---|---|---|
| `_iob` | `stdin`/`stdout`/`stderr` are `&_iob[0..2]` | 16 × 88-byte FILE (`sysroot/abi/stdio-file.facts`) |
| `__lc_ctype`, `__lc_ctype_ptr` | `isalpha` etc. macros: `obj->mask[c]`, `obj->upper[c]`, `obj->lower[c]` for 0 ≤ c ≤ 256; `iswalpha` macros use `max_wc`, `qmask`, `qidx` | handle 24 bytes, `obj` at 0; `_LC_ctype_t` 144 bytes |
| `__lc_charmap`, `__lc_charmap_ptr` | `MB_CUR_MAX` = `obj->cm_mb_cur_max` | `_LC_charmap_t` 160 bytes, `cm_mb_cur_max` at 104 |
| `__setjmp` | IBM's static setjmp/longjmp stubs (below) | array of code addresses |
| `sys_errlist`, `sys_nerr` | `sys_errlist[err]` / `err <= sys_nerr` idiom | `char *` table, 128 slots (errno 0..127); `sys_nerr` = 127, the highest valid index *(assumed)* |
| `sys_siglist` | `sys_siglist[sig]` | `char *` table, 65 slots (signal 0..64, `_NSIG`) *(assumed)* |

## Wave 1 exports (missing-exports plan, Task 0)

`libc/src/aix/wave1.c` provides the three quick-win families that unblock
15 IBM 64-bit programs (missing-exports usage analysis, wave 1): `rpmatch`,
`sys_errlist`/`sys_nerr`/`sys_siglist` and the `_B1_load` stub. Facts:

- Export classes match AIX's list (`sysroot/libs/libc.a/shr_64.o.exports`):
  the three table symbols are `RW` data, `rpmatch` and `_B1_load` are `DS`
  functions (verified on the built `shr_64.o`).
- `sys_errlist`/`sys_nerr`: indexed by the AIX errno value
  (`sysroot/abi/macros.facts`: EPERM 1 ... EOVERFLOW 127); `sys_nerr` is
  the highest valid index, so `err <= sys_nerr` never reads past the
  table. The strings are the public AIX/BSD ones *(assumed)* — not yet
  recorded as measured facts; a VM probe can tighten them (the probe
  `tests/aixemu/progs/m3wave1.c` checks EPERM/ENOENT/EINVAL/ECONNREFUSED/
  ENOSYS). Undefined errno slots and slot 0 carry fallback strings, never
  NULL.
- `sys_siglist`: indexed by the AIX signal number (macros.facts: SIGHUP 1
  ... SIGVTALRM 34), sized to the headers' `_NSIG` (65); standard BSD-style
  strings *(assumed)*, fallback strings for undefined slots.
- `rpmatch`: de-facto (glibc/AIX) first-character semantics *(assumed)* —
  "y"/"Y" → 1, "n"/"N" → 0, anything else (including NULL and "") → -1.
- `_B1_load`: undocumented internal (the batch/cron job loader imported by
  at/atq/atrm/cronadm/crontab/ipcs/ps/cron; no header declares it). TODO #4
  allows ENOSYS stubs: it returns -1 and sets `ENOSYS` *(assumed)*.

## M3 missing-exports waves 2-4 + stubs (missing-exports plan, Tasks 1-6)

The branch `missing-exports` (14 commits) provided the 77 binary-imported
names in usage order, minus the M2 loader pair and the deferred libc128
family. The facts below are the contracts each family settled on. The
per-wave working reports were kept outside this repository (they cite
the IBM binaries in `private/`); the durable, checkable record is this
section plus the probes `tests/aixemu/progs/m3*.c` and the suite
`tests/m3/run.sh`. Export classes match AIX's list throughout (verified on
the built `shr_64.o`).

- **C++ hooks (wave 2a):** `__run_initial_ctors`/`__run_final_dtors` run
  the exec-loaded program's static ctor/dtor tables by scanning the data
  segment for the `__rtinit` signature (no loader on this branch; the
  scan contract is *(assumed)*, measured against the aixkit/binutils
  `__rtinit` layout: reserved and pad words 0, init at 0x18, fini at
  0x38, zero flags, a printable NUL-terminated name from 0x58, and a
  descriptor whose code word lies below the data base; anything else is
  skipped, so a false match never calls through a zero descriptor). Usage-analysis correction: IBM's `libc++.a` does
  NOT import the hooks — the real importers are fsck64/logredo64 (their
  loader sections), and neither binary carries an `__rtinit` table (the
  hooks are startup-template members there).
- **`__x*` locale-object sweep (wave 2b):** the 32 names are thin
  adapters over the current global locale (musl's locale/ctype model);
  `__xopen_locale` returns the C handle for "C"/"POSIX"/NULL and NULL
  otherwise (no locale archive on this target). Documented divergence
  from AIX: a process opening two locales gets handle-insensitive
  results — the current locale governs every handle (localex.c header).
  `mbstate_t` is AIX's `char *` while musl keeps the state behind the
  pointer — same exposure as the public mbrtowc/wcrtomb.
- **AF\* attribute files (wave 2c):** the record-file API per IN/AFdefs.h
  (hand-declared; the open headers do not carry it). The record format
  is *(assumed)*: line-based records, `*` comments, whitespace-separated
  `name=value` tokens with C escapes, NULL-name-terminated attribute
  arrays; `_AF_rmutex` is *(assumed)* a 64-byte AIX-model pthread mutex
  (word[1]=2 static-initialiser flag) so helper code locking it through
  this libc's pthreads operates on a valid object.
- **regcmp/regex (wave 3):** the SVR4/AIX regcmp dialect behind musl's
  POSIX ERE engine (the AIX-layout `regex_t` this libc stages). The
  mapping is *(assumed)* and probe-pinned (m3wave3): regcmp compiles the
  concatenation of its `(char *)0`-terminated arguments; `* . [..] ^ $ +
  {m,n}` and `( )` are operators; `(re)$n` copies the group's match to
  regex's (n+1)th argument after the subject (output arguments are read
  only up to the highest `$n` the pattern names, so callers that request
  no capture may pass anything there); `?` and `|` are literals; `\c` is
  the literal c; `]` is literal first in a class, also after `[^`. regex
  returns a pointer just past the match and sets `__loc1` (exported data)
  to its start, NULL for no match. The token is one malloc'd block (ERE
  text plus the `$n` map), so `free(token)` releases it completely;
  regex recompiles per call.
- **aclx\* (wave 3):** ENOSYS stubs — the kernel ACL syscalls
  (`__statxacl`/`__chxacl`/`__aclxcntl`) are imported and re-exported
  (unix.imp) but libc has no internal declaration for them, aixemu does
  not implement them, and the kernel ABI is undocumented here (TODO #4).
- **Security/user-db + singletons (waves 3/4, task 6):** ENOSYS stubs
  (-1/ENOSYS; NULL for the pointer-returning getvfs\* pair) for
  GetUserAttrsUID, MatchAnyAuthsList, getauthdb, setauthdb, putpfileattr,
  kleenup, clrlock, ttylock, ttylocked, naccept, setpri, getvfsbyname,
  getvfsbytype, fshlpr_perror, invalid_reference, getuinfo, getuinfo_r,
  getuinfox, gettimer, the 7 utmp/utmpx `_r` names, and `__loadx`
  (M2 merge note: load/loadbind are M2's loader work). The utmp/utmpx
  `_r` + getuinfo names have zero 64-bit usage (analysis §5.2;
  32-bit-relevant only). `quotagroup` is NOT a stub: measured in IBM's
  libc as a `char*` data export pointing at "system" (the default quota
  group; qfname points at "quota").
- **nlist64 (wave 4):** the XCOFF symbol-table reader per `<nlist.h>`
  (private reference — the open sysroot carries no nlist.h): `struct
  nlist64 {union{char *_n_name}, long long n_value, short n_scnum,
  union{unsigned short _n_type}, char n_sclass, char n_numaux}` and
  `int nlist64(const char *file, struct nlist64 *nl)` — the BSD reader:
  the caller's array is terminated by a NULL OR empty n_name (the BSD
  convention; both stop the walk), each named entry is looked up in the
  file's XCOFF symbol table (32- or 64-bit), not-found entries are
  zeroed *(assumed)*. XCOFF layout facts measured on an aixkit-built
  object and cross-checked against aix-nm, matching binutils' open
  format headers: XCOFF64 filehdr 24B (f_symptr u64@+8, f_nsyms u32@+20,
  nsyms counts primary AND aux entries); XCOFF32 filehdr 20B (f_symptr
  u32@+8, f_nsyms u32@+12); syments 18B both formats (XCOFF64: value
  u64@+0, string-table offset u32@+8; XCOFF32: 8-byte name union@+0 —
  inline when the first word is nonzero, else the u32 string offset at
  +4 — value u32@+8, scnum i16@+12, type u16@+14, sclass@+16,
  numaux@+17); the string table follows the symtab (u32 size incl.
  itself, offsets relative to the size field); aux entries (numaux ×
  18B) are skipped while walking. Names compare in full (a string-table
  name must be NUL-terminated inside the table). A file that ends right
  after its symbol table has no string table, which the format allows
  when every name is inline; a symbol naming a string-table offset then
  makes it a truncated file (-1, EIO) *(assumed)*.
- **ntoa family (wave 4):** `inet_ntop6_zone`'s mapping measured from
  IBM's implementation: `inet_ntop(AF_INET6=24)` on the sockaddr_in6
  address at +8, plus `"%" + the decimal sin6_scope_id (u32 at +24)`
  when nonzero. `link_ntoa`/`iso_ntoa` formats are *(assumed)* (IBM's
  formatters are table-driven, not reconstructable): colon-separated
  lowercase hex of the link address (after the interface name), and
  contiguous lowercase hex of the ISO address bytes; both return static
  buffers (the classic non-reentrant ntoa convention).
- **Private-reference assertions (flagged — not repo-verifiable):** the
  `sys/timers.h` mapping `#define gettimer(a,b) (getinterval(a,b))`
  (private reference; the open sysroot carries no sys/timers.h) and
  `<usersec.h>`'s unprototyped K&R form of putpfileattr
  (`extern int putpfileattr();` under _NO_PROTO; the !_NO_PROTO section
  suggests `(char *, char *, void *, int)` — unverified, so the stub
  uses a guess-free void form). Both are interface facts read from the
  private reference headers, recorded here per the clean-room rules.

## getc/putc macros

AIX's `getc`/`putc` macros (thread-safe variants) first set the stream
orientation in `_flag` (bits `0xC000`), then decrement `_cnt` and use
`*_ptr++`, calling `__filbuf(f)` / `__flsbuf(c, f)` when `_cnt` goes
negative.

## setjmp/longjmp stubs in IBM programs

IBM compilers link stubs from `libc.a(longjmp_64.o)` into programs. Each loads
the address of libc's `__setjmp` into r9 and branches (`bctr`, caller's TOC
and LR intact):

- to `__setjmp[0]` with an operation code in r5 (also copied into CR6/CR7):
  `setjmp` 2, `ukey_setjmp` 3 (r4 = jmp_buf + 684), `sigsetjmp` 6,
  `_setjmpx` 8, `setjmpx` 10, `ukey_setjmpx` 11 (r4 = jmp_buf + 1028),
  `sigsetjmpx` 14, `_longjmp` 16, `longjmp` 18, `siglongjmp` 22,
  `_longjmpx` 24, `longjmpx` 26, `siglongjmpx` 30. Bit 0x10 marks a longjmp,
  0x02 saving/restoring the signal mask, 0x04 the `sig` forms;
- to `__setjmp[2]` for `_setjmp`.

r3 is the jmp_buf and r4 the value (longjmp) or save-mask flag (sigsetjmp).
The jmp_buf layout is private to libc.

## Locale numbering

- Categories: `LC_COLLATE` 0, `LC_CTYPE` 1, `LC_MONETARY` 2, `LC_NUMERIC` 3,
  `LC_TIME` 4, `LC_MESSAGES` 5, `LC_ALL` −1; masks are not `1 << category`
  (`LC_COLLATE_MASK` 1, `LC_CTYPE_MASK` 2, `LC_MESSAGES_MASK` 4,
  `LC_MONETARY_MASK` 8, `LC_NUMERIC_MASK` 16, `LC_TIME_MASK` 32).
- `nl_langinfo` items are small integers (`D_T_FMT` 1 … `NOEXPR` 62;
  `sysroot/abi/macros.facts`); `CODESET` is "ISO8859-1" in the C locale.
- `strftime` has two AIX conversions, `%sD` and `%sT`: the locale's short
  date and short time (`%m/%d/%y`, `%H:%M` in the C locale). IBM's `ls -l`
  uses `%b %e %sT`.

## Startup and exit

- libc's `__mod_init(phase)` is called by the exec initialisation routine
  (r19) with phases 4 and 5 before any module initialisers
  (`docs/abi/aixemu.md`).
- crt0 writes `__crt0v`, `__malloc_user_defined_name`; reads `__n_pthreads`
  (`docs/abi/crt0-64.md`).
- `exit()` asks the system loader to run module terminators through the
  per-process loader block at `*(&errno + 16)`: callback table at +8,
  terminate entry at +80, called with the block.
- The exec context holds argv at `&errno − 272 + 32`.

## Kernel calls used (contracts beyond `docs/abi/aixemu.md`)

Marked *(assumed)* where the contract is inferred, not yet observed on AIX.

| Call | Contract |
|---|---|
| `getdirent64(fd, buf, n)` | AIX `struct dirent` records; returns bytes, 0 at end |
| `statx(path, buf, len, cmd)`, `fstatx`, `statxat(dirfd, …)` | `STX_64X` 0x10 fills `stat64x` (64-bit `st_size` at 40), else `struct stat` |
| `kopenxat(dirfd, path, flags, mode, ext)` | as openat |
| `mmap(addr, len, prot, flags, fd, off)` | AIX `MAP_SHARED` 1, `MAP_PRIVATE` 2, `MAP_ANONYMOUS` 0x10, `MAP_FIXED` 0x100 |
| `_poll(fds, nfds, timeout)` | `struct pollfd` as POSIX; high 16 bits of nfds count message queues; AIX `POLL*` bits |
| `_select(nfds, r, w, e, tv)` | AIX `struct timeval` {i64 s; i32 µs} |
| `_nsleep(req, rem)` | `timestruc_t` {i64 s; i32 ns} *(assumed)*; at 32-bit {i32 s; i32 ns} (abi32.md) |
| `getrlimit64`/`setrlimit64(res, rl)` | {u64 cur, max}; AIX `RLIMIT_*` numbering; infinity 0x7fff…ffff |
| `getuidx`/`setuidx(which, …)` | `ID_EFFECTIVE` 1, `ID_REAL` 2, `ID_SAVED` 4 |
| `kgetpgidx`, `kgetsidx`, `_sigsuspend`, `_sigpending`, `__semop`, `_thread_self` | as getpgid, getsid, sigsuspend, sigpending, semop, gettid *(assumed)* |
| sockets (`connext`, `accept1`, `ngetsockname`, `_esendto`, `_enrecvfrom`, …) | as the BSD calls; contracts verified on AIX 7.2 — see § Sockets below |

Successful kernel calls **never clear `errno`**: a failed call's errno
persists through every later success (observed repeatedly on the AIX 7.2 VM
— probes ksocket-io, ksockopts, kloader-dl). Neither aixlibc nor probe code
may assume `errno == 0` after a successful call.

## Sockets (verified on the AIX 7.2 TL4 SP2 VM, 2026-12-09)

Probes: `tests/aixemu/progs/ksocket-basic.c`, `ksocket-io.c`,
`ksocket-opts.c` (kernel calls imported from `/unix` via
`tests/aixemu/progs/ksocket.imp`), plus `krecvfrom.c` and `ksockopts.c`,
which compare the raw kernel entries against the public IBM libc calls as
oracle. Contracts:

- Lifecycle as the BSD calls: `socket`/`bind`/`listen`/`connext`/`accept1`.
  `connext` on a closed port fails r=-1 with the observed errno 78 (recorded
  as observed; note `sysroot/abi/macros.facts` maps 78 to `ETIMEDOUT` and
  79 to `ECONNREFUSED` — the symbol mapping is not settled, the number is
  the fact). `accept1` on a bound-but-not-listening fd: errno 22 (EINVAL).
  `shutdown` on an unconnected socket: errno 76 (ENOTCONN).
- `accept1(fd, sockaddr *, len *)` fills the peer address and `*len`
  (observed `*len`=16, family AF_INET=2, full addr).
- `ngetsockname`/`ngetpeername` fill the full address (port + addr),
  `*len`=16.
- `_esend`/`_erecv` return byte counts; data exact. `_esendto` returns the
  byte count. `_esendmsg`/`_enrecvmsg`: r = total bytes across the iov,
  data exact, `msg_flags`=0.
- `_enrecvfrom(fd, buf, len, flags, from, fromlen)`: this layout is correct
  (krecvfrom: the 5-arg form without the flags slot fails outright —
  r=-1/EAGAIN, consumes nothing; a swapped out-arg form "receives" data but
  never fills the address).
- **Connected TCP sockets never fill the sender address**: r = byte count,
  `*fromlen`=0, `from` untouched — identical through the public IBM libc
  `recvfrom`, so this is genuine AIX semantics (POSIX leaves the from
  address unspecified for connected sockets), not a probe or dispatcher
  artifact.
- Unconnected UDP **does** fill the sender address (family, port, addr,
  `*fromlen`=16). Raw-vs-public difference: the raw kernel entry sets
  `sin_len`=16; IBM libc's public `recvfrom` leaves `sin_len`=0. Everything
  else is byte-identical.
- Implementation note: aixemu's handlers fill the sender address on
  connected TCP too, via a `getpeername` fallback for the POSIX-facing
  gates (POSIX leaves the address unspecified there) — see
  `docs/abi/aixemu.md`.
- `fromlen` is honoured as in-capacity: in=0 → no fill, out=0 (AIX does
  *not* report the needed length like Linux); in=4 → partial fill
  (`sin_len`/family/port written, addr left 0), out=16; in≥16 → full fill,
  out=16.
- NULL `from`/`fromlen` is accepted on TCP (raw and public) and on UDP
  through the raw entry (data still received, no fault). The public
  `recvfrom` on UDP with NULL is *(assumed)* the same: krecvfrom does not
  probe that combination.
- `getsockopt` read-backs are option-specific encodings (ksockopts): for
  the SOL_SOCKET boolean flags (SO_DEBUG, SO_REUSEADDR, SO_KEEPALIVE,
  SO_BROADCAST, SO_REUSEPORT) the value is **the option NUMBER when the
  option is enabled (any non-zero set), 0 when disabled** — not an echo
  (SO_DEBUG set(2) reads back 1). Numeric and type options return real
  values: RCVBUF/SNDBUF default 16384, set/get exact (no doubling);
  SO_TYPE 1 (TCP) / 2 (UDP); SO_ERROR 0.
- The public IBM libc `getsockopt` does **not** transform: it returns the
  same option-number encodings, and raw-set/public-get and public-set/
  raw-get are mutually visible in both directions. Our pass-through
  dispatcher is correct.
- `getsockopt` optlen contract: writes min(optlen, 4) bytes of the value
  (most-significant first), sets `*optlen` = min(optlen, 4), returns 0 even
  for optlen < 4.
- SO_KEEPALIVE is TCP-only: setting it on a UDP socket fails r=-1, errno 22
  (EINVAL).
- AIX `EADDRINUSE` is **67** (matches `sysroot/abi/macros.facts`).
  SO_REUSEADDR/SO_REUSEPORT: `setsockopt` succeeds and the kernel stores the
  option (read-back = the option number). Whether they permit two live
  binds to the same addr:port is *(assumed)* not: the 2026-12-09 run saw
  the second bind fail with EADDRINUSE, but a socket bound without either
  option still held the port during those binds, and TCP SO_REUSEPORT was
  not tried. ksockopts now runs each case on fresh sockets and a fresh
  port (UDP and TCP, with neither, SO_REUSEADDR, SO_REUSEPORT); re-run it
  on the VM to settle this.

## Clocks

As AIX's libc: `CLOCK_REALTIME` nanoseconds = (time base +
`_system_TB_config[0]`) × `Xint` / `Xfrac` (`_system_configuration` +116,
+120); `CLOCK_MONOTONIC` the same without the offset. `_system_TB_config`
holds 64-bit elements, big-endian in memory (measured on the VM, M5 task 0:
`docs/abi/abi32.md`).

## Public sigaction() wiring (M4)

`sigaction()` (the public API) is served through the `_sigaction` kernel
call — the same one the probes import directly:

- `libc/src/aix/syscall.c` carries a `SYS_rt_sigaction` case converting
  musl's `__libc_sigaction` request into the AIX call, and the kernel's
  oldact readback back into musl's buffer. Before it, the public API was
  ENOSYS under aixlibc (probe ksigpub: -1/109 on every phase).
- musl's `struct k_sigaction` (with `SA_RESTORER` defined on this
  target) is **32 bytes**: `{handler @0, flags @8, restorer @16,
  mask[2] @24}`; musl copies only the **8 mask bytes** (`_NSIG/8`), and
  musl's `sigaddset` produces exactly the kernel's AIX bit layout (word
  s/64, bit (sig−1)%64), so the mask crosses as 8 raw bytes with no bit
  reordering.
- Conversion: handler and AIX flag bits pass through; **`SA_RESTORER`
  (0x04000000) is stripped** — the only Linux-ism musl adds (the AIX
  kernel call has no restorer slot; the delivery trampoline handles
  return). Signal numbers are AIX values end to end (staged headers);
  the kernel validates 1..64 with its a2l mapping.
- musl keeps **no userland handler table for dispatch** — dispatch is
  fully kernel-side (its `handler_set` bitmap is posix_spawn bookkeeping
  only).

## users/groups: built-in AIX-format database (M4)

Under aixemu the open libc must never resolve users/groups from the
**host's** `/etc/passwd`/`/etc/group` (an AIX guest seeing root's home
`/root`, shell `/bin/bash`, gid 0 named "root" is looking at Linux
data). AIX's `getpwnam`/`getpwuid`/`getgrgid` are libc-internal (no
kernel call — nothing in `libc/unix.imp`), so this is a libc-side
contract, implemented as a **built-in minimal table** in
`libc/src/aix/users.c` (no host-file reads, no methods emulation):

- Values (AIX 7.2 VM record): `getpwnam("root")`/`getpwuid(0)` → name
  `root`, passwd `""` (empty, not "x"), uid 0, gid 0, gecos `""`, dir
  `/`, shell `/usr/bin/ksh`; `getgrgid(0)` → name **`system`** (AIX gid
  0; Linux's is "root"), passwd `!`, gid 0, `gr_mem[0]` `root`.
- Layout: the **open sysroot's 7-field `struct passwd`** (name, passwd,
  uid, gid, gecos, dir, shell — 48 bytes) and 4-field `struct group`
  (32 bytes). The VM's raw slot dump reads correctly through these
  headers on AIX — the interop contract, not AIX's documented 9-field
  reading with `pw_change`/`pw_class`.
- Negative lookups → `NULL` with **errno = 3**. Note the oddity,
  recorded as observed: AIX's errno table (`sysroot/abi/.../errno.h`)
  numbers `ENOENT` 2 and calls **3 `ESRCH`** — the value AIX's lookups
  leave is not `ENOENT`. The constant is named `NOENTRY` in the source
  so the oddity stays visible.
- Provided set: `getpwnam/getpwuid/getpwnam_r/getpwuid_r`,
  `getgrnam/getgrgid/getgrnam_r/getgrgid_r`, `getpwent/setpwent/endpwent`,
  `getgrent/setgrent/endgrent`. The iterators rewind (AIX's `getpwent`
  reopens after `endpwent`) *(assumed* — the VM did not exercise them*).
  Iteration exhaustion returns NULL without touching errno (musl's
  behavior; "no more entries" is not a failed lookup).
- Mechanism: `libc/build.sh` compiles an explicit source list and links
  all objects directly (a duplicate definition is a link error), so the
  six musl passwd/group readers are **dropped** by a build-list entry,
  not overridden at a path: `passwd/getpwent.c`, `getpw_r.c`, `getpw_a.c`,
  `getgrent.c`, `getgr_r.c`, `getgr_a.c`. The exported surface is
  unchanged (exports/missing byte-identical before and after).
- Side effect verified: the unexplained `socket(1, 80001, 0, ...)`
  unimplemented-call noise during lookups was musl's `__nscd_query()`
  (reached from the file-scan miss path) — gone with the built-in path.

### users/groups known gaps (deferred, documented)

- `initgroups`/`getgrouplist` still walk the host's `/etc/group` (musl's
  code, unchanged; `initgroups` is an AIX export, so reachable). The
  supplementary-group list AIX gives root (VM: 7 groups 0 2 3 7 8 10 11)
  is not derivable from the ruled data and `initgroups` ends in a
  `setgroups` kernel call — deferred rather than guessed; implement over
  the built-in table when a consumer appears.
- `getusershell`/`setusershell`/`endusershell` read the host's
  `/etc/shells` (different API/file; pre-existing) — deferred, same
  class.
- The table is minimal by ruling: root + system only. `getpwuid(1)`
  (daemon on the VM) returns NULL + errno 3 where AIX would return
  daemon; extending it is a two-line change once there is oracle data.
- `getgroups` still returns the host's count (kernel-side, `aixemu/
  fs.c`) — out of the libc scope, observation only.
- Guest-visible system identity: uname's `nodename`/`gethostname`
  report `aixemu` (or `$AIXEMU_NODENAME`) — the host hostname never
  leaks through libc either (`docs/abi/aixemu.md` § System
  information).

## Kernel threads (verified on AIX 7.2 TL4 SP2 with probes in tests/aixemu/progs)

- `thread_create(0, 0)` reserves a kernel thread and returns its id.
- `thread_setstate(id, struct tstate *new, struct tstate *old)` starts it.
  `struct tstate` (64-bit) is 904 bytes: `struct __context64` at 0 (576
  bytes: `gpr[32]` at 0, `msr` 256, `iar` 264, `lr` 272, `ctr` 280, `cr` 288,
  `fpscr` 296, `fpr` 312), `int **errnop_addr` 576, `sigmask` 584, `psig` 616,
  `policy` 648, `priority` 652, `flags` 656, `flagmask` 660, `userdata` 664,
  `sigaltstack` 680, `ptid` 744. A thread runs with gpr1 (stack), gpr2 (TOC),
  gpr3 (argument) and gpr13 as given and starts at `iar`; `msr` 0 is accepted.
- The kernel stores the thread's errno at `**errnop_addr` — and writes it
  **unconditionally**: a NULL `errnop_addr` SIGSEGVs on AIX (observed on the
  VM, probe r13.c); aixemu tolerates NULL.
- `thread_terminate()` ends the calling thread; `_thread_self()` returns the
  caller's id (the kernel export is `_thread_self`, not `thread_self`).
- `thread_tsleep`/`thread_twakeup` returned immediately in every probe; their
  contract is not established, so aixlibc does not use them.
- r13 is the AIX 64-bit thread pointer: reserved register, preserved across
  function calls, not restored across system calls (AIX 7.2 register-
  convention docs). Verified stable across calls and kernel calls under
  aixemu with tests/aixemu/progs/r13.c, and on the AIX 7.2 VM with the
  same probe: the main thread starts with the sentinel value
  `0xbadc0ffee0ddf00d`, stable across calls; a worker's r13 (set from
  tstate gpr13) is stable across function calls AND kernel calls (close).
- The thread-start contract aixlibc uses: tstate gpr1 = stack, gpr2 = TOC,
  gpr3 = argument, gpr13 = thread pointer, iar = entry; `errnop_addr` at
  +576 points at a word holding the address of the thread's errno cell, and
  the kernel stores the thread's errno there.
- `thread_kill(tid, sig)` delivers `sig` to the one kernel thread `tid`
  *(assumed on AIX: observed under aixemu only)*. Verified under aixemu (tests/aixemu/progs/kthread-sig.c): a SIGUSR1
  thread_killed to a thread that has it blocked stays pending and runs that
  thread's handler when it unblocks, and the handler's `_thread_self()` is
  the target's id -- the delivery is thread-directed, not process-directed.
  `thread_kill` is not among AIX libc's re-exported symbols (probes import
  it from `/unix` directly); aixemu implements it with `tgkill` to the
  thread's Linux tid.
  The sig-0 form is an existence check without signalling: `thread_kill(tid,
  0)` returns ESRCH once the thread is gone (POSIX `pthread_kill(t, 0)`
  error-checking semantics). aixlibc's td-reuse death gate
  (`__aix_td_alloc`, libc/src/aix/pthread.c) relies on this to wait out an
  exiting thread's stack before recycling it. The contract is *(assumed)*
  on AIX -- the sig-0 semantics have not been observed on the VM (the VM
  threads runs predate the death gate); exercise it in the VM regression:
  `thread_kill(dead_tid, 0)` must fail with ESRCH, and a live tid must
  return 0. Under aixemu, `thread_terminate` clears the thread's table
  entry and `thread_kill` on a cleared id fails with ESRCH from that table
  without calling `tgkill` (aixemu/ext.c); `tgkill(tid, 0)` is used only
  while the entry is live. The threads test's recycle churn (330/330 runs)
  checks that every churned thread completes with the gate in place; it
  does not check the sig-0 return value itself. The gate's spin cap bounds
  the damage if an AIX kernel ever differs.
- `exit()` while other kernel threads run terminates the whole process with
  the exit status *(assumed on AIX: observed under aixemu only)*. Verified
  under aixemu (tests/aixemu/progs/kthread-exit.c:
  four threads spinning on a flag, `exit(3)` -> status 3, no hang): the
  kernel's `_exit` is Linux `exit_group`, which ends every thread; a
  per-thread exit would leave the threads alive and the process hanging
  (the probe was checked against that mutant).

## Pthread object layouts

Measured with `tools/abicheck.py libc/abi/pthread_objects.spec --sysroot
private/sysroot` against the AIX 7.2 reference headers; the numbers are
committed in `libc/abi/pthread_objects.facts`. Each sync object is a struct of
`long` words (64-bit); the static-initializer flag is a single word set to
`_PTH_FLAGS_INIT` (= `_PTH_FLAGS_INIT64` = 2). The flag word and value below
are read from the header initializers. Behaviour on real AIX is verified for
the once flag word (VM `threads` run, 2026-12-09: the test sets
PTHREAD_ONCE_INIT's word[5] = 2 by hand and `pthread_once` runs the routine
exactly once). The mutex and cond static initializers are *(assumed)*: that
run initialises both with `pthread_mutex_init`/`pthread_cond_init`, so it
exercises only the zero lock word and the cond sequence, not the
`PTHREAD_MUTEX_INITIALIZER`/`PTHREAD_COND_INITIALIZER` flag words. The
rwlock flag word remains measured-from-headers only.

| Type | Size (B) | Word array (private header) | Flag word | Static initializer |
|---|---|---|---|---|
| `pthread_mutex_t` | 64 | `__mt_word[8]` | `[1]` = 2 | `PTHREAD_MUTEX_INITIALIZER` |
| `pthread_cond_t` | 48 | `__cv_word[6]` | `[4]` = 2 | `PTHREAD_COND_INITIALIZER` |
| `pthread_rwlock_t` | 80 | `__rw_word[10]` | `[0]` = 2 *(assumed)* | `PTHREAD_RWLOCK_INITIALIZER` |
| `pthread_barrier_t` | 40 | `__br_word[5]` | — | none in headers |
| `pthread_once_t` | 72 | `__on_word[9]` | `[5]` = 2 | `PTHREAD_ONCE_INIT` |
| `pthread_spinlock_t` | 24 | `__sp_word[3]` | — | none in headers |

- `pthread_t` is `unsigned int` (4 bytes); `pthread_attr_t` and the other attr
  types are `void *` (8 bytes).
- `pthread_barrier_t` and `pthread_spinlock_t` have no static-initializer macro
  in the reference headers; they must be set up with `pthread_barrier_init` /
  `pthread_spin_init`.
- The private headers name the word arrays (`__mt_word`, …); the open overlay
  (`sysroot/include-aix/bits/alltypes.h.in`) declares the same sizes as
  `struct { long __opaque[N]; }`. Sizes agree; only the member names differ.

## libpthreads.a(shr_xpg5_64.o) (ours)

`libc/pthread/shr_xpg5_64.c` builds our `libpthreads.a(shr_xpg5_64.o)` as a
thin re-export of libc's private `__aixlibc_pthread_*` symbols (the
libiconv pattern: one forwarding wrapper per function, imports bound from
`libc.a(shr_64.o)` via `-bI`). Public types are declared by hand in the
module (inside the libc build `pthread_t` is sed'd to a pointer):
`pthread_t` is `unsigned int` (the kernel thread id), `pthread_attr_t` and
the other attr types are `void *`, `sigset_t` is 4 words. Programs linked
`-lpthreads` run under aixemu against `build/libc/libpthreads.a`; the
loader resolves their `pthread_*` imports from our module, whose
`__aixlibc_pthread_*` imports bind to `build/libc/libc.a(shr_64.o)`.

- Implemented export set (v1; `libc/pthread/implemented.exports`, a subset
  of `sysroot/libs/libpthreads.a/shr_xpg5_64.o.exports`):
  `pthread_create/join/detach/self/equal/exit`,
  `pthread_setcancelstate`, `pthread_testcancel`, `pthread_sigmask`,
  `pthread_mutex_init/lock/unlock/trylock/destroy`, `pthread_once`,
  `pthread_cond_init/destroy/signal/broadcast/wait/timedwait`,
  `pthread_rwlock_init/destroy/rdlock/wrlock/tryrdlock/trywrlock/unlock`,
  `pthread_barrier_init/destroy/wait`,
  `pthread_spin_init/lock/trylock/unlock/destroy`,
  `pthread_attr_init/destroy/setstacksize/getstacksize/setdetachstate/getdetachstate`
  — plus the crt0 hook symbols `__pth_init` and `__pthread`.
  The rest of AIX's export list is not provided.
- `__multi_threaded`/`__n_pthreads` are **re-exported** by this module:
  imported from `libc.a(shr_64.o)` and listed in the export file (the
  standard XCOFF re-export — the same mechanism libc uses for its kernel
  imports — so libc still owns the single instances; the module's export
  entries carry the `UA` data class, as our libc's re-exported kernel data
  does). Not optional: a program linked `-lpthreads` has crt0's
  `__n_pthreads` reference bound to this module (the link-time stub archive
  exports it), and the real AIX loader **fails resolution outright** when
  the module does not export it — observed on AIX 7.2 TL4 SP2: "Symbol
  __n_pthreads (number 21) is not exported from dependent module
  /tmp/aixkit-lib/libpthreads.a[shr_xpg5_64.o]". (Earlier ruling — "exported
  by `libc.a(shr_64.o)` only, unresolved import is harmless" — was wrong:
  harmless under aixemu's load-time warning, fatal under the real loader.)
  The re-export is verified locally (module links clean, `-lpthreads`
  program loads with no unresolved imports) and on the AIX 7.2 VM: the
  `threads` runtime test under `LIBPATH` resolves it and passes (`OK
  threads (counter=6 mutex=40000 once=1 cond=1 detach=1 tls=1 reclaim=1)`,
  2026-12-09).
- No `__tls_get_addr`/`__tls_get_mod` (no `__thread` support in v1; the
  per-thread state is the td behind r13, not ELF TLS).
- crt0 hook chain (`docs/abi/crt0-64.md`): `libpthreads.a(init_64.o)` calls
  `__pth_init(a, b, (int)c, __pthread)` via the `__pth_init_routine` hook.
  **The firing of the hook slot is verified on the AIX 7.2 VM** (kpth-fire.c
  variant A, which defines its own `__pth_init_routine`): the loader/crt0
  path calls `__pth_init_routine` automatically and unconditionally at
  startup, before main, even in a plain binary with no pthreads import;
  observed arguments `(0, 0x110000768, 2)`. Our module's
  `__pth_init`/`__pthread` resolve and are callable on the VM (pth-hooks
  under `LIBPATH` calls them directly). That startup reaches our
  `__pth_init` through the kit's `init_64.o` on its own is *(assumed)*:
  pth-hooks calls it directly, and kpth-fire's intercept variant (B2)
  supplies its own `__pth_init` and, as first documented, extracted the
  kit's open `init_64.o` rather than IBM's (the build line now takes it
  from `private/vm-ref/libpthreads.a`). Our `__pth_init` records nothing — all state is set
  up lazily at the first `pthread_create` — and `__pthread` is a zeroed
  16-word blob; both remain sufficient. Not established: the
  IBM-internal `__pth_init` semantics (nothing in v1 needs them). Note:
  aixemu does not fire the chain (docs/abi/crt0-64.md), so programs relying
  on hook side effects behave differently under emulation.
- Attr objects are ours: `struct { long stacksize; long detachstate; }`
  behind the public `void *` handle. The public attr entry points take
  `pthread_attr_t *` — a slot holding the handle (AIX usage:
  `pthread_attr_init(&attr); pthread_create(&t, &attr, ...)`) — and
  `pthread_create` reads the object through the slot when it is non-NULL
  (stack size + detach state; `EINVAL` for a NULL object in a non-NULL
  slot). Defaults: stack size `TD_STACK` (256 KiB), detach state joinable.
  `pthread_attr_setstacksize` rejects
  sizes below `PTHREAD_STACK_MIN` (16384, `sysroot/abi/macros.facts`) and
  sizes above `LONG_MAX` (the stored size is a `long`).
- Stack size *(verified on the AIX 7.2 VM, probe kstack.c)*: AIX's default
  pthread attr is **196608 bytes (192 KiB)**; a thread created with a NULL
  attr reports **198792** via `pthread_getattr_np` — the only live-thread
  stack accessor (no `pthread_getstacksize_np` exists). Empirically usable:
  ≥ 200704 and < 202752 bytes, with **no on-demand growth** (overflow is a
  hard SIGSEGV). Our `TD_STACK` 262144 (256 KiB) is larger than AIX's real
  default — safe direction (more headroom), not byte-identical; exact
  parity would be a one-line change to 196608.
- Cancel state is inert in v1: there is no `pthread_cancel` and no
  cancellation point, so `pthread_setcancelstate` reports the constant
  previous state (`PTHREAD_CANCEL_ENABLE`, 1 on AIX per
  `sysroot/abi/macros.facts`) and `pthread_testcancel` never
  fires. `pthread_sigmask` forwards to the kernel's `sigprocmask`: every
  pthread is a kernel thread with its own mask, so the kernel call acts on
  the caller's mask; it returns 0 or the positive error number.
- `pthread_barrier_wait` returns 0 for every arriver (no
  `PTHREAD_BARRIER_SERIAL_THREAD` designation, v1).

## Loader interface (verified on the AIX 7.2 TL4 SP2 VM, 2026-12-09)

Black-box facts about the system loader surface, recorded to feed the
`dlopen`/`load` TODO. Source: probes kloader-dl (13/13), kloader-block,
kload (12/12) and kblock-call, run on the VM in three rounds
2026-12-09 (round-2/3 facts: the kload-probes and blockcall reports).
Runtime-printed `dlerror` texts are recorded as observed.

- `dlopen("./libgreet.a(shr_64.o)", RTLD_NOW|RTLD_MEMBER)` returns a
  **small-integer handle** (h=3, not a pointer); each dlopen call returns a
  NEW handle for the same member (h2=4). dlopen runs the module's
  constructors (the dlsym'd function observed `init=42`). `dlerror` is
  one-shot (the second call returns null) and carries catalog messages —
  e.g. "0509-022 Cannot load module shr_64.o. / 0509-026 System error..."
  for a nonexistent member; a missing symbol yields "Function not
  implemented (kloader_nosuch_symbol)".
- errno conventions: ENOENT 2 (nonexistent member), EACCES 13 (path is not
  an archive), EINVAL 22 (bogus handle, double `dlclose`, `dlsym(NULL,
  ...)`). `dlclose(h)` → 0; a second `dlclose(h)` → r=22, errno=22
  (refcount).
- `load(path, flags)`: fails (entry=0, errno=2) for flags 0..0x80; requires
  `L_LOADMEMBER` = 0x100 (discovered by flag scan). On success it returns
  the module's **DATA base** address, is idempotent (a second load returns
  the same entry), and does NOT clear errno on success (a stale 2 observed).
- `loadbind(0, entry, entry)` → r=0. `unload(entry)` → r=0 (twice; the
  module still appears in the loadquery list afterwards); `unload` of a
  bogus address → -1, errno=22 (EINVAL).
- `loadquery` (`sys/ldr.h`) lists loaded modules with their textorg/dataorg
  (observed: exe, libiconv.a, libi18n.a, nls/loc/en_US__64, libgreet.a,
  libcrypt.a, libc.a).
- `/unix` exports `kload` and `kloadquery` (`libc/unix.imp`) — the
  kernel-side load services. `load`/`unload` and
  `dlopen`/`dlsym`/`dlclose`/`loadquery` are libc exports; `loadbind` is a
  kernel re-export class (SV3264) import.
- The per-process loader callback block at `*(&errno + 16)` holds a
  callback table with **15 contiguous valid descriptors** (+0..+112, all
  one TOC — one module; probe kloader-block, containment-fixed). From
  +120 the words read back as PowerPC instruction codes — the walk has
  left the table into the loader module's text — and a NULL word at +328
  bounded the scan. The +80 entry is the terminate-modules entry
  (corroborated: after state damage the process dies in exit processing,
  consistent with the documented `exit`/`__modfini64` path).
- **The loader-block entries are NOT black-box callable** (probe
  kblock-call: 14 entries × 7 shapes, fresh process per pair, VM). The
  loader-module region is mapped read-only and the entry prologues write
  through r2 at entry-specific offsets (+0 → r2+0x400, +48/+56 → r2+0;
  proven: r2=0 moves the fault to 0x400, r2=toc faults on the read-only
  page at toc+0x400). With r2=block (writable) entry +0 validates its
  path argument (bogus → 0/ENOENT), but the load path then needs
  per-process state below the block that cannot be provisioned (mmap
  refused). **No entry is identified with contract-level confidence** —
  a negative result, verified on the VM.
- `/unix` `kload(r3=path, r4=flags, r5 ignored)` (probe kload, VM):
  needs the same member bit as public `load` — 0x100 (`L_LOADMEMBER`; a
  single-bit scan over 0x1..0x40000 found 0x100 the only bit that
  succeeds). Returns a nonzero **mapped, readable address that is NOT
  the module data base** (stable within a process, varying across
  processes). Registers nothing with the user loader (the public
  `loadquery` list is unchanged afterwards). errno untouched on success.
  Failure shapes return 0 with errno set (ENOENT without the member bit
  or for a bogus path; ENOEXEC for a whole archive without `(member)`
  syntax). **A successful `kload` poisons the process for the public
  loader** when the module was not publicly loaded first: `load()`
  afterwards → 0/ENOMEM and the `loadquery` walk → SIGSEGV (observed).
- `/unix` `kloadquery(cmd, buf, len)` (probe kload, VM): accepts cmds
  1, 3, 4, 5, 6 (cmd 3 returns the LIBPATH `"/usr/lib:/lib"`);
  `L_GETINFO` (2) → -1/EINVAL, so it is **not the public `loadquery`** —
  the `ld_info` chain is built in user space, not by the kernel. The
  buffer length is validated (too small → ENOMEM); errno untouched on
  success; non-destructive (public `load`/`loadquery` still work
  afterwards).
- **Ruling (rounds 2–3):** the system-loader-entry route and the `kload`
  route are both rejected; aixlibc implements the loader API itself — a
  mini-loader (module parse/map/relocations/constructors) in aixlibc.
  Copy the errno semantics: loader calls leave errno untouched on success.
  (Sources: kload-probes-report §6 and blockcall-report §6; probes
  tests/aixemu/progs/kload.c and tests/aixemu/progs/kblock-call.c,
  VM-verified.) The ruling's "own loader block keeping the documented
  shape" was NOT needed in the end: the guest mini-loader binds a loaded
  module's imports itself (running-libc self-export binding, below), so
  no loader-block callbacks were added on either side and aixemu is
  unchanged.

### Implementation status (M2, 2026-12-09; VM-verified)

aixlibc now implements the full API over its own mini-loader
(`libc/src/aix/loader.c` + `loader.h`; the core's private interface is
`__aix_loader_open/sym/info/close/data_base` + `open_plain/live/slot_drop`
in `libc/private.exports`):

- **API set** (all eight in AIX's export list, exported by
  libc.a(shr_64.o)): `dlopen/dlsym/dlclose/dlerror` (from `<dlfcn.h>`),
  `loadquery` (from `<sys/ldr.h>`), and `load/loadbind/unload` —
  **no open header declares the last three**; their prototypes are the
  AIX 7.2 Technical Reference forms recorded in kloader-dl.c
  (`void *load(const char*, unsigned, const char*)`,
  `int loadbind(int, void*, void*)`, `int unload(void*)`), marked
  *(assumed)* in the code. LibraryPath is accepted and ignored (the
  oracle never exercises path search; dependencies resolve relative to
  the cwd).
- **Oracle verification**: kloader-dl's 13/13 contract set reproduces
  under aixemu AND on the VM with our libs (handles small-int + new per
  call, dlerror one-shot + the recorded
  catalog/strerror/"Function not implemented (<name>)" patterns, errno
  ENOENT 2 / EACCES 13 / EINVAL 22, load's L_LOADMEMBER 0x100 + DATA-base
  return + idempotence + errno-untouched-on-success, loadbind/unload,
  loadquery sees the module). kloader-dl does not check that the
  constructor ran (greet returns a positive count either way); the
  constructor evidence is the -O0 kmod2/kmod3 probes (below). dlsym
  returns the descriptor address (dataorg+8 for functions — the
  fnptr-is-descriptor convention, docs/abi/aixemu.md).
- **Contract status after VM verification** (kmodref + kmod2 probes;
  this list is the tracked summary, the raw session results are not in
  the repository):
  - fini-on-dlclose **VERIFIED on the VM** — the dtor runs when the last
    reference goes (IBM refcount parity: two handles of one module → the
    dtor runs once, on the last close).
  - handle-reuse-after-close **VERIFIED** — both libcs reuse the handle
    value (ours: lowest free slot).
  - refcount IBM-parity **VERIFIED** — module identity = canonicalized
    path (realpath) + member; one handle = one reference; plain and
    member opens are distinct identities; load()'s reference is held by
    the module table (the load cache IS the table).
  - errno-untouched-on-success **VERIFIED** (stale errno after successful
    load, as observed for IBM).
- **loadquery scope divergence (ruled):** our list holds the modules the
  mini-loader loaded (dlopen and load), identity-deduped — one record
  per module. The system-loaded modules (libc.a, libiconv.a, locale
  modules...) and the main program are not reproducible from guest code
  (the loader block carries no module info). The kloader-dl gate
  ("loadquery sees libgreet") passes. An empty list is just the
  next-word 0 — ambiguous with a one-record list by the chain format
  alone, so probes must zero their buffer before querying (kmodref
  does).
- **Loader edge contracts** (not VM-observed; from IBM's public
  load/loadquery documentation or chosen for safety):
  - `load()` returns the module's entry point (the relocated o_entry
    descriptor) when the module has one, else the data base
    *(assumed)*; `loadbind`/`unload` accept either value. Our kit's
    -shared modules have no entry point (o_snentry 0, o_entry -1), so
    the observed data-base return (obs 12) is that fallback.
  - `loadquery(L_GETINFO)` writes the whole list or nothing: a buffer
    too small for every record is -1/ENOMEM *(assumed)*. Each record is
    the 48-byte prefix, the filename, NUL, the member name (empty for a
    plain file), NUL, padded to 8 (sys/ldr.h layout).
  - A module is in the table while it loads. A cyclic import (A imports
    B imports A) binds to the in-progress module without a reference,
    so there is one copy and no reference cycle; a reentrant open of a
    module whose open is still in progress (e.g. from a dependency's
    constructor) fails EBUSY *(assumed)*, and loadquery does not list
    it yet.
  - `libc.a(shr_64.o)` (or member-less `libc.a`) imports always bind to
    the running libc; such a dependency is never loaded from a file.
  - Malformed modules and archives (tables outside the loader section,
    unterminated names or import strings, bad import ids, relocation
    operands past a mapping, archive member chains that loop) fail
    EINVAL; an allocation failure during an open fails ENOMEM instead
    of aborting.
- **Recorded limitations (v1):**
  - `/unix` imports of a loaded module stay unresolved: guest code has
    no /unix symbol table. The libc chain works (a loaded module's
    libc.a imports bind to the RUNNING libc's own exports — a
    link-time-generated self-export table, `self_export` in loader.c;
    no second mapping, no duplicated state), so printf-style chains
    through the running, already-bound libc are fine; a loaded module
    calling a kernel function DIRECTLY would still fault.
  - Not fully thread-safe: registry/table mutations are __lock-guarded,
    but module loading runs outside the lock — two concurrent opens of
    the SAME module may double-load (the single-threaded API contract
    covers current usage; a reentrant init entry sees the registered
    module).
  - **AIX's libc.a does not export plain `strcmp`** (only millicode
    ___strcmp64; docs/abi/crt0-64.md): kit-clang programs calling
    strcmp with runtime args emit an import that cannot resolve from a
    faithful libc.a. Probes/tests hand-roll equality instead.
  - Constructor verification needs -O0 modules: clang drops unused
    static constructors at -O1+ and constant-folds simple ones — the
    "init=42" observation in libgreet (-O2) was a compile-time constant,
    not evidence the ctor ran (the oracle's inference was unsound; real
    ctor/dtor evidence is the -O0 kmod2/kmod3 modules, VM-verified).
- The per-process loader callback block at `*(&errno + 16)` holds a callback
  table with **≥15 entries** (mapped +0..+112 by probe kloader-block). All
  mapped entries share one TOC (one module). The +80 entry is confirmed as
  the terminate-modules entry (the `exit`/`__modfini64` path). Walking past
  the valid region dereferences garbage and SIGSEGVs (signal containment
  since implemented — see above). M4 progress (probes kload0/klbc; details and the
  bounded-dlopen evidence in `docs/abi/aixemu.md` § User-space loader
  block): **+0 = the runtime load** (data base, idempotent, ENOENT — the
  `load()` contract above, now working for IBM-libc guests under aixemu)
  and **+16 = a check/query whose return 0 lets `dlopen` proceed** (the
  "check/query" reading is an interpretation of the observed cmd=2 only
  *(assumed)*). The post-load callbacks (+72/+104/+24) remain unidentified.

## Atomicity: lwarx/stwcx. reservations

The 64-bit POWER load-synced / store-conditional pair is the only atomic
read-modify-write primitive aixlibc's locks use (musl's `a_cas`, `a_swap`,
`a_fetch_add` in `libc/arch/aix/atomic_arch.h` are built from it). The
reservation contract, measured under aixemu and true of the ISA:

- `lwarx` (load word and reserve) loads a word **and** establishes a
  reservation on its address.
- `stwcx.` (store word conditional) performs the store **only if** the
  calling thread still holds a reservation on that exact address; it returns
  a success bit either way (CR0 bit 2, masked as `0x20000000` in
  `a_sc`). A `stwcx.` with **no preceding `lwarx`** has no reservation and
  therefore **always fails** — it never stores. This was measured directly
  (Task 2): a bare `stwcx.` returned failure with the word unchanged, while
  `lwarx` + `stwcx.` on the same address succeeded.
- The reservation is cleared by any successful store to the reserved region
  and by a context switch, so a acquire/release pair must re-establish it
  with `lwarx` every attempt.

Consequence for libc: a spin acquisition must be the `lwarx`/`stwcx.` pair
(`a_cas(l, 0, 1)`), never a bare `stwcx.`; a release is a plain store after a
`sync` (`a_pre_llsc()`), not a conditional store. This is an interface fact
about the primitive, not about any IBM implementation.

## User context: the four context functions (ENOSYS stubs, *(assumed)*)

AIX exposes the user-context interface through `<sys/ucontext.h>`, and AIX
itself ships `<ucontext.h>` as a thin `#include <sys/ucontext.h>` alias (guard
`_H_UCONTEXT`). The open libc mirrors that exactly: `sysroot/include-aix/
ucontext.h` is the same thin alias, and `sysroot/include-aix/sys/ucontext.h`
declares the four functions against `ucontext_t` (the AIX prototype shape,
under the same feature-test macros as the `ucontext_t` definition):
`getcontext(ucontext_t *)`, `setcontext(const ucontext_t *)`,
`makecontext(ucontext_t *, void (*)(), int, ...)`,
`swapcontext(ucontext_t *, const ucontext_t *)`.

The `ucontext_t` / `mcontext_t` layouts are the AIX ones already in
`bits/signal.h` (ucontext_t 688 B embedding `struct __context64`; `struct
__extctx` 4096 B), regression-checked by `sysroot/abi/sigcontext.spec` (21/21)
and `extctx.spec` (10/10). The layouts were already in place; the exposure and
the four functions are the addition.

The four are provided as ENOSYS stubs (`libc/src/aix/context.c`). The AIX
headers give only the prototypes; the save/restore *contract* (which GPRs/FPRs/
VRs, MSR handling, extctx VMX-vs-VSX, signal-mask semantics) is undocumented
in any available source, and no consumer in the tree calls them (the M4 signal
probes fill the context in the kernel, not through libc). Rather than invent
semantics they report the operation unavailable. Contracts *(assumed)*:

| Function | Stub behaviour *(assumed)* |
|---|---|
| `getcontext(uc)` | `errno = ENOSYS` (109), returns -1 |
| `setcontext(uc)` | `errno = ENOSYS`, returns -1 |
| `makecontext(uc, fn, argc, ...)` | `errno = ENOSYS` (void — errno is the only signal) |
| `swapcontext(ouc, uc)` | `errno = ENOSYS`, returns -1 |

`ENOSYS` = 109 is a measured AIX fact (`bits/errno.h`). The return conventions
(-1 + errno; void sets errno only) follow the POSIX shape implied by the
prototypes; the AIX headers do not state them. Verified under aixemu:
`getcontext` returns -1 / errno 109 (probe `tests/aixemu/progs/crypt-ucontext.c`).

## libcrypt: a remainder-only stub archive

IBM's `libcrypt.a(shr_64.o)` exports eight names (XCOFF loader section, AIX
7.2 TL4 SP2 reference): `salt_len`, `max_history_size`, `encrypted_pw_passlen`,
`_valid_crypted`, `crypt`, `crypt_r`, `max_pw_passlen`, `getpass_auto`. Six of
those eight — `crypt`, `crypt_r`, `salt_len`, `max_history_size`,
`encrypted_pw_passlen`, `max_pw_passlen` — are **also** exported by
`libc.a(shr_64.o)` on AIX (IBM's own libc.a carries the same six), so they
belong to `libc.a`. Our open `libc.a` implements `crypt` and `crypt_r` (musl's
`src/crypt`). It does **not** yet implement the four password-policy names
`salt_len`, `max_history_size`, `encrypted_pw_passlen` and `max_pw_passlen`:
a program links against them (the sysroot `libc.a` stub exports them) but they
are unresolved at run time under aixlibc, and `libc/build.sh` lists them in
`build/libc/missing`. Their contracts are not yet established, so they are an
open parity gap. Only `_valid_crypted` and `getpass_auto` are libcrypt-only
(absent from IBM's libc.a entirely).

Our `sysroot/libs/libcrypt.a` therefore exports **only the two libcrypt-only
names** (`_valid_crypted`, `getpass_auto`, class `DS`) as link-only stubs.
This is deliberate, driven by runtime behaviour: the AIX link order puts
`-lcrypt` before the implicit `-lc`, so if libcrypt.a re-exported `crypt` the
linker would bind a program's `crypt` reference to `libcrypt.a(shr_64.o)` — and
aixlibc has no runtime `libcrypt` module, so the program would fail at run time
with `aixemu: cannot find libcrypt.a`. Keeping the six in `libc.a` alone is
what makes `-lcrypt` + `crypt()` resolve and run (the real crypt is musl's, in
`libc.a(shr_64.o)`). `_valid_crypted` / `getpass_auto` have no consumer in the
tree, so link-only stubs suffice. Verified: `-lcrypt` + `crypt()` links and
runs, and the two remainder names link with `-lcrypt` (probe
`tests/aixemu/progs/crypt-ucontext.c`).

## VM verification status (AIX 7.2 TL4 SP2, session of 2026-12-09)

Verified on the real VM during the 2026-12-09 session (probes in
`tests/aixemu/progs/`, run via `vm/remote.sh`):

1. r13 stability across kernel calls — probe r13.c on the VM (main-thread
   sentinel `0xbadc0ffee0ddf00d`; worker r13 stable across function and
   kernel calls; the kernel's unconditional errno write / NULL-errnop
   SIGSEGV observed).
2. crt0 hook chain — probes kpth-fire.c and pth-hooks: the loader fires
   `__pth_init_routine` at startup and our `__pth_init`/`__pthread` resolve
   and are callable; the automatic call of our `__pth_init` through the
   kit's `init_64.o` is *(assumed)* (see § libpthreads).
3. Default pthread stack size — probe kstack.c: AIX default attr 196608
   (192 KiB), NULL-attr thread 198792 via `pthread_getattr_np`, usable
   ≥ 200704 / < 202752, no on-demand growth. Our `TD_STACK` 262144 is
   larger (safe); exact parity is an optional one-line change, not
   required.
4. `build/runtime/threads` on the VM with `LIBPATH` pointing at our
   libraries — passes: `OK threads (counter=6 mutex=40000 once=1 cond=1
   detach=1 tls=1 reclaim=1)`.
5. The once static-initializer flag word and the lock-word-zero assumption —
   verified by the VM threads run; the mutex and cond static-initializer
   flag words are *(assumed)* (the run initialises both explicitly; see
   § Pthread object layouts).
6. Big-endian cond-seq and pipe/poll futex timing — verified by the VM
   threads run (cond wait/signal correct on real AIX).
7. kloader-block containment and entry identification — probes
   kloader-block (6/6 contained walk) and kblock-call (identification
   sweep: no entry black-box callable; § Loader interface records the
   ruling).

Still open:

- The remaining loader callback entries, and the post-load `dlopen`
  path (+72/+104/+24 — `load()` itself works; see § Loader interface).
- Storage class of `__n_pthreads`/`__multi_threaded`: our libpthreads
  module exports them as `UA` (the real AIX list carries `RW`); the `UA`
  re-export resolves on the real loader (the VM threads run passed), but
  the class difference is otherwise not characterised.

## 32-bit `libc.a(shr.o)` (M5, branch `32bit`)

Built by `libc/build.sh --target=powerpc-ibm-aix` (musl 1.2.6 `arch/powerpc`
+ the 32-bit arch layer `libc/arch/aix32/` + `libc/src/aix/` width-conditional
glue), 827 files, 0 failures, `-m32 -mcpu=604` (the pre-isel Book-A baseline
— see `docs/abi/aixemu.md` § 32-bit guests; the ABI/names/classes are
unaffected by the codegen baseline). The kernel boundary is the same as
64-bit: `/unix` imports via `libc/unix.imp32` (667 names; the survey measured
662/669 present in the 32-bit `/unix` surface), `syscall3264` keyword, no
platform forks in `libc/`.

### Export surface: 3394 names

`build/libc32/exports` = **3341** names (the VM's `shr.o` export surface —
`sysroot/libs/libc.a/shr.o.exports`, names+classes measured from the VM) +
**45** private `__aixlibc_*` (our libpthreads re-export surface, as at
64-bit) + **8** plain string names AIX does not export
(`strcmp`/`strcpy`/`memcpy`/`strcat`/`memmove`/`strncpy`/`strncat`/`bcopy`,
class `DS` — clang's `powerpc-ibm-aix` emits plain calls for explicit uses;
M5 task 5 pieces 3+4; at 64-bit the static member `string_64.o` fills the
same gap instead — see `docs/abi/crt0-32.md`). Stub discipline unchanged:
1688 ENOSYS functions + 185 empty data objects, each *(assumed)*-marked
(the TODO #4 pattern). The 32-bit-only legacy `NC*`/`NL*`/`wstr*` names and
the 64-bit-only names are handled by the measured set comparison (task 3).

### Width-conditional code (64-bit path verbatim)

- `libc/src/aix/start.c`: the errno-relative exec-context reads
  (`exec_argv`, `__aix_term_modules`) are 64-bit layout facts (errno is 8
  bytes at ctx+272 there; 4 bytes at 32-bit) — reading them at 32-bit
  returned layout-dependent garbage and crashed the argv scan / exit path
  (measured: the task-3 VM-gate segfault class). At 32-bit: `exec_argv`
  returns 0 (`__progname` stays "" *(assumed)*), module terminators are
  skipped (C++ static destructors at exit = M5 follow-up; the gate programs
  are C). A later task can capture argv from `__mod_init`'s registers.
- `libc/src/aix/stdio.c`: the AIX FILE façade over musl streams. 32-bit
  AIX FILE is 32 bytes with a different field order (`abi32/stdio-file.facts`)
  and no unused field, so the musl stream behind an AIX FILE lives in a side
  table (`iom_*`, IOMAX 256 *(assumed)* sufficient) populated for `_iob` at
  start-up and for heap FILEs by wrap()/fclose.
- `libc/src/aix/locale.c`: `_LC_ctype_t` 80 bytes / `_LC_charmap_t` 108
  bytes at 32-bit (`abi32/locale.facts`; 64-bit: 144/160 — do NOT transfer);
  wchar_t is 2 bytes, so the case tables are wchar_t-wide. Class bits
  width-invariant.
- `libc/src/aix/compat.c`: `struct sigvec` 12 bytes at 32-bit
  (`abi32/sigvec.facts`; 64-bit: 16).
- `libc/src/time/clock_gettime.c`: 32-bit TB path (mftbu loop + TB pair
  read, decomposition arithmetic) — *(assumed)*: compiles and is
  mathematically exact but never measured against AIX 32-bit.
- `libc/src/aix/setjmp.c`: the AIX `__setjmp` stub table + `sj_entry` asm
  are **64-bit-only** (the `std`/`stfd`/`ld`/`lfd` encodings are in the
  32-bit object): 32-bit setjmp/longjmp through IBM's static stubs is
  untested and likely broken. musl's own C setjmp is separate; no gate
  program exercises the AIX stub path at 32-bit. Follow-up.

### Toolchain notes (measured)

- **binutils' objcopy corrupts XCOFF32** (2.47; even a plain copy — measured;
  llvm-readobj/binutils objdump reject the result). The 32-bit millicode
  rename loop is therefore skipped; libc's internal `.___memmove`/`.___bzero`
  resolve via the XO millicode imports instead — the same way IBM's own
  shr.o uses them. The 64-bit objcopy path is unaffected.
- **32-bit libgcc builtins**: shr.o carries the four di3 builtins
  (`.divdi3`/`.moddi3`/`.udivdi3`/`.udivmoddi4`) internally; the kit's
  `libgcc.a` is 64-bit-only, so a 32-bit *program* referencing them (heavy
  64-bit arithmetic) would fail to link. Proper fix: a 32-bit compiler-rt
  build (follow-up).
- **GNU ld's XCOFF32 disassembly of linked SREs decodes in the wrong
  instruction mode** (prints `cax/cal/rlinm/cmpli` — a disassembler
  artifact, NOT the crash cause and not a codegen problem; pre-link objects
  decode as clean 32-bit ISA 2.0x). Do not chase it again.

### Native proof on the VM (AIX 7.2 TL4 SP2, M5 task 6)

Setup: stage `build/libc32/libc.a` (`shr.o`) into a VM directory and set
`LIBPATH` to it (`vm/remote.sh`; the directory persists between calls —
`vm/remote.sh` no longer wipes, task 5).

**Discriminator (strict — proves OUR shr.o resolved, not IBM's):** probe
`tests/aixemu/progs/k32priv.c` imports `__aixlibc_pthread_self`/
`__aixlibc_pthread_equal` — private symbols ONLY the open shr.o exports.

- Control (default blibpath `/usr/lib:/lib/`): load FAILS —
  `0509-136 Symbol __aixlibc_pthread_equal ... is not exported from
  dependent module /usr/lib/libc.a(shr.o)`. Proves the probe really imports
  the private symbols AND that IBM's shr.o exports none of them.
- Under `LIBPATH=<our dir>`: LOADS and RUNS — `P1 __aixlibc_pthread_self:
  <ktid>`, `P2 __aixlibc_pthread_equal(self,self): 1`, `k32priv: done`,
  exit 0. The native run resolved against OUR shr.o. (Same binary under
  aixemu32: also passes — `exec32.sh`.)

**IBM's `/usr/bin/{echo,head,cat}` (32-bit XCOFF, 0x01DF) under that
LIBPATH** (READ-ONLY invocations; baseline = IBM's shr.o via the default
path):

| tool | baseline (IBM shr.o) | under our shr.o (LIBPATH) |
|---|---|---|
| `echo hello` | `hello` | runs (rc 0, NO SIGSEGV) but prints only `\n` — arguments dropped |
| `head -n 2 f` | `l1`/`l2` | runs (rc 0) but reads STDIN (`kread(0)`=0 EOF) instead of `f`; no output |
| `cat f` | `l1`/`l2`/`l3` | runs (rc 0) but never opens `f` (`truss`: catopen ENOENT ×4 on C/C.UTF-8 paths, `fstatx(1)`, `close(1)`, `_exit(0)`) |

`truss` on echo: baseline `kwrite(1, "hello\n", 6)`; ours a single
`kwritev(1, ..., 1)` = 1 byte. **Conclusion:** task 5's emulator-only
SIGSEGV does NOT reproduce natively (ruling 1's prediction: real POWER runs
IBM code — the SIGSEGV is an aixemu32/libc-fidelity limit, not a native
one); our shr.o loads and runs natively; but the tools' output is wrong —
a real fidelity gap in the open 32-bit libc (fix-round candidate; itemized
below). The milestone goal "32-bit IBM tools work under LIBPATH on the VM"
is therefore NOT achieved natively (see `docs/HANDOFF.md` TODO 6).

**Root cause of the wrong output (measured): `main`'s `argc` is garbage
under IBM's 32-bit crt0 + our shr.o.**

- Probe `k32px` (IBM crt0, our shr.o via LIBPATH): `p_xargc` = 4 correct,
  `argv`/`envp` correct — only `main`'s `argc` parameter = -249267544.
- The garbage value = 0xF1247AA8 = the runtime address of our `__setjmp`
  data symbol (module data base 0xF1247100 + shr.o offset 0x9a8 — verified
  via `nm` offsets + an address-dump probe).
- Our `__aix_setjmp_init` — the LAST init call in `start()` — returns with
  **r3 = &__setjmp** (pre-link object disassembly: `lwz r3,0(r2)` loads
  TOC[0] = &__setjmp and uses it as the store base, never reloaded before
  `blr`); our module's **TOC[0] = &__setjmp**.
- Probe `k32regs`: at `main` entry `r14` = 4 (the argc carrier) INTACT in
  both runs, r2/r15/r16 identical — so argc is not register-passed to
  `main`; the corruption is in crt0's path from its saved state to
  `main`'s argc parameter, which passes through state our shr.o leaves
  (r3 = &__setjmp / TOC[0]).
- Boundary conditions: IBM crt0 + IBM shr.o → correct; our crt0 + our
  shr.o → correct (task-3 VM gate: a 32-bit program prints its argc and
  exits 0). The gap is specifically our 32-bit `__mod_init`/`start` exit
  state vis-à-vis IBM's crt0.
- IBM crt0's exact register/TOC contract is black-box (clean room — no
  disassembly of IBM code). Fix-round experiment: call IBM's `__mod_init`
  descriptor from a probe, read r2/r3/r14-r16 after return (the inline-asm
  form `mr %0, 2` works; `bl` to an external symbol crashes clang 19's
  assembler), and align our 32-bit `__mod_init`/`start` exit state.

**Secondary gap — `catopen` finds no catalog.** musl's `catopen` (oflag≠0)
takes `%L` from `nl_langinfo(_NL_LOCALE_NAME(LC_MESSAGES))`; measured on
the VM under our shr.o: it returns **"C"** even after `setlocale(LC_ALL,
"")` = `en_US` (our setlocale does not propagate the locale name into
musl's `loc->cat[]`), and musl hardcodes `%c` = "UTF-8" — so catopen
searches `C/cat.cat`, `C.UTF-8/...` (measured: 4 ENOENT opens) and returns
-1, while IBM's finds `en_US/cat.cat` (`access`=0). Whether catopen=-1
alone breaks cat is masked by the argc gap above.

**Emulator path (aixemu32)** — the same IBM binaries SIGSEGV there
(`docs/abi/aixemu.md` § 32-bit execution status); task 5 piece 2's
stat/dirent/sigset/pread64 fixes are emulator-path requirements and remain
in place. The kit-built 32-bit echo/head/cat equivalents
(`tests/aixemu/progs/tools32_*.c`) run to exit 0 under aixemu32
(`exec32.sh`), exercising the same kernel-call path through our stack.
