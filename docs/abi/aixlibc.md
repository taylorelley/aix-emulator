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
| `_nsleep(req, rem)` | `timestruc_t` {i64 s; i32 ns} *(assumed)* |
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
- NULL `from`/`fromlen` is accepted on TCP and UDP, raw and public (data
  still received, no fault).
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
  option (read-back = the option number), but on AIX 7.2 they do **not**
  permit two live binds to the same addr:port — a second bind with either
  option set still fails with EADDRINUSE (TCP and UDP).

## Clocks

As AIX's libc: `CLOCK_REALTIME` nanoseconds = (time base +
`_system_TB_config[0]`) × `Xint` / `Xfrac` (`_system_configuration` +116,
+120); `CLOCK_MONOTONIC` the same without the offset.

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
- `thread_kill(tid, sig)` delivers `sig` to the one kernel thread `tid`.
  Verified under aixemu (tests/aixemu/progs/kthread-sig.c): a SIGUSR1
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
  return 0. Under aixemu the behaviour is verified by the threads test's
  recycle churn (330/330 runs): `tgkill(tid, 0)` reports ESRCH after
  `thread_terminate`, and the gate's spin cap bounds the damage if an
  AIX kernel ever differs.
- `exit()` while other kernel threads run terminates the whole process with
  the exit status. Verified under aixemu (tests/aixemu/progs/kthread-exit.c:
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
the mutex, cond and once objects (VM `threads` run, 2026-12-09 — a
statically initialised mutex locks/unlocks and statically initialised
cond/once work); the rwlock flag word remains measured-from-headers only.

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
  **The firing is verified on the AIX 7.2 VM** (probes kpth-fire.c — three
  variants including one linked against IBM's real `init_64.o` — and
  pth-hooks under `LIBPATH`): the loader/crt0 path calls
  `__pth_init_routine` automatically and unconditionally at startup, before
  main, even in a plain binary with no pthreads import; observed arguments
  `(0, 0x110000768, 2)`. Our module's `__pth_init`/`__pthread` resolve and
  are called on the VM. Our `__pth_init` records nothing — all state is set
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
  sizes below `PTHREAD_STACK_MIN` (16384, `sysroot/abi/macros.facts`).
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
  previous state (`PTHREAD_CANCEL_ENABLE`) and `pthread_testcancel` never
  fires. `pthread_sigmask` forwards to the kernel's `sigprocmask`: every
  pthread is a kernel thread with its own mask, so the kernel call acts on
  the caller's mask; it returns 0 or the positive error number.
- `pthread_barrier_wait` returns 0 for every arriver (no
  `PTHREAD_BARRIER_SERIAL_THREAD` designation, v1).

## Loader interface (verified on the AIX 7.2 TL4 SP2 VM, 2026-12-09)

Black-box facts about the system loader surface, recorded to feed the
`dlopen`/`load` TODO. Source: probe kloader-dl (13/13) and probe
kloader-block, run on the VM. Runtime-printed `dlerror` texts are recorded
as observed.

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
- The per-process loader callback block at `*(&errno + 16)` holds a callback
  table with **≥15 entries** (mapped +0..+112 by probe kloader-block). All
  mapped entries share one TOC (one module). The +80 entry is confirmed as
  the terminate-modules entry (the `exit`/`__modfini64` path). Walking past
  the valid region dereferences garbage and SIGSEGVs — signal containment
  is not yet implemented. M4 progress (probes kload0/klbc; details and the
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

## VM verification status (AIX 7.2 TL4 SP2, session of 2026-12-09)

Verified on the real VM during the 2026-12-09 session (probes in
`tests/aixemu/progs/`, run via `vm/remote.sh`):

1. r13 stability across kernel calls — probe r13.c on the VM (main-thread
   sentinel `0xbadc0ffee0ddf00d`; worker r13 stable across function and
   kernel calls; the kernel's unconditional errno write / NULL-errnop
   SIGSEGV observed).
2. crt0 hook chain — probes kpth-fire.c and pth-hooks: the loader fires
   `__pth_init_routine` at startup and our `__pth_init`/`__pthread` resolve
   and are called (see § libpthreads).
3. Default pthread stack size — probe kstack.c: AIX default attr 196608
   (192 KiB), NULL-attr thread 198792 via `pthread_getattr_np`, usable
   ≥ 200704 / < 202752, no on-demand growth. Our `TD_STACK` 262144 is
   larger (safe); exact parity is an optional one-line change, not
   required.
4. `build/runtime/threads` on the VM with `LIBPATH` pointing at our
   libraries — passes: `OK threads (counter=6 mutex=40000 once=1 cond=1
   detach=1 tls=1 reclaim=1)`.
5. Static-initializer flag words and the lock-word-zero assumption —
   verified by the VM threads run (a statically initialised mutex locks
   and unlocks on real AIX).
6. Big-endian cond-seq and pipe/poll futex timing — verified by the VM
   threads run (cond wait/signal correct on real AIX).

Still open:

- kloader-block: signal containment past the valid callback-table region
  (the M4 probes kload0/klbc walk it with containment); the remaining
  callback entries, and the post-load `dlopen` path (+72/+104/+24 —
  `load()` itself works; see § Loader interface).
- Storage class of `__n_pthreads`/`__multi_threaded`: our libpthreads
  module exports them as `UA` (the real AIX list carries `RW`); the `UA`
  re-export resolves on the real loader (the VM threads run passed), but
  the class difference is otherwise not characterised.
