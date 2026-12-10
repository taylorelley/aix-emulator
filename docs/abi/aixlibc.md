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
  is not yet implemented. **Which entries `dlopen`/`load` actually use is
  NOT yet identified** (M2 work).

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

Still open:

- kloader-block: signal containment past the valid callback-table region,
  and identification of which entries `dlopen`/`load` use (M2 work; see
  § Loader interface).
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
