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
| sockets (`connext`, `accept1`, `ngetsockname`, `_esendto`, `_enrecvfrom`, …) | as the BSD calls *(assumed; not yet exercised)* |

## Clocks

As AIX's libc: `CLOCK_REALTIME` nanoseconds = (time base +
`_system_TB_config[0]`) × `Xint` / `Xfrac` (`_system_configuration` +116,
+120); `CLOCK_MONOTONIC` the same without the offset.

## Kernel threads (verified on AIX 7.2 TL4 SP2 with probes in tests/aixemu/progs)

- `thread_create(0, 0)` reserves a kernel thread and returns its id.
- `thread_setstate(id, struct tstate *new, struct tstate *old)` starts it.
  `struct tstate` (64-bit) is 904 bytes: `struct __context64` at 0 (576
  bytes: `gpr[32]` at 0, `msr` 256, `iar` 264, `lr` 272, `ctr` 280, `cr` 288,
  `fpscr` 296, `fpr` 312), `int **errnop_addr` 576, `sigmask` 584, `psig` 616,
  `policy` 648, `priority` 652, `flags` 656, `flagmask` 660, `userdata` 664,
  `sigaltstack` 680, `ptid` 744. A thread runs with gpr1 (stack), gpr2 (TOC),
  gpr3 (argument) and gpr13 as given and starts at `iar`; `msr` 0 is accepted.
- The kernel stores the thread's errno at `**errnop_addr`.
- `thread_terminate()` ends the calling thread; `_thread_self()` returns the
  caller's id (the kernel export is `_thread_self`, not `thread_self`).
- `thread_tsleep`/`thread_twakeup` returned immediately in every probe; their
  contract is not established, so aixlibc does not use them.
- r13 is the AIX 64-bit thread pointer: reserved register, preserved across
  function calls, not restored across system calls (AIX 7.2 register-
  convention docs). Verified stable across calls and kernel calls under
  aixemu with tests/aixemu/progs/r13.c; *(VM verification pending)*.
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
are read from the header initializers — **measured-from-headers, not yet
behaviour-verified on AIX**.

| Type | Size (B) | Word array (private header) | Flag word | Static initializer |
|---|---|---|---|---|
| `pthread_mutex_t` | 64 | `__mt_word[8]` | `[1]` = 2 *(assumed)* | `PTHREAD_MUTEX_INITIALIZER` |
| `pthread_cond_t` | 48 | `__cv_word[6]` | `[4]` = 2 *(assumed)* | `PTHREAD_COND_INITIALIZER` |
| `pthread_rwlock_t` | 80 | `__rw_word[10]` | `[0]` = 2 *(assumed)* | `PTHREAD_RWLOCK_INITIALIZER` |
| `pthread_barrier_t` | 40 | `__br_word[5]` | — | none in headers |
| `pthread_once_t` | 72 | `__on_word[9]` | `[5]` = 2 *(assumed)* | `PTHREAD_ONCE_INIT` |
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
  The re-export is verified locally (module links clean, `-lpthreads` program
  loads with no unresolved imports); the VM re-run is covered by checklist
  item 4 below.
- No `__tls_get_addr`/`__tls_get_mod` (no `__thread` support in v1; the
  per-thread state is the td behind r13, not ELF TLS).
- crt0 hook chain (`docs/abi/crt0-64.md`): `libpthreads.a(init_64.o)` calls
  `__pth_init(a, b, (int)c, __pthread)` via the `__pth_init_routine` hook.
  Our `__pth_init` records nothing — all state is set up lazily at the first
  `pthread_create` — and `__pthread` is a zeroed 16-word blob; its
  size/contents are not established on AIX. Both contracts *(assumed*,
  VM verification pending: run a `-lpthreads` program on the VM with
  `LIBPATH` pointing at our libraries).
- Attr objects are ours: `struct { long stacksize; long detachstate; }`
  behind the public `void *` handle. The public attr entry points take
  `pthread_attr_t *` — a slot holding the handle (AIX usage:
  `pthread_attr_init(&attr); pthread_create(&t, &attr, ...)`) — and
  `pthread_create` reads the object through the slot when it is non-NULL
  (stack size + detach state; `EINVAL` for a NULL object in a non-NULL
  slot). Defaults: stack size `TD_STACK` (256 KiB, *(assumed*, VM
  checklist), detach state joinable. `pthread_attr_setstacksize` rejects
  sizes below `PTHREAD_STACK_MIN` (16384, `sysroot/abi/macros.facts`).
- Cancel state is inert in v1: there is no `pthread_cancel` and no
  cancellation point, so `pthread_setcancelstate` reports the constant
  previous state (`PTHREAD_CANCEL_ENABLE`) and `pthread_testcancel` never
  fires. `pthread_sigmask` forwards to the kernel's `sigprocmask`: every
  pthread is a kernel thread with its own mask, so the kernel call acts on
  the caller's mask; it returns 0 or the positive error number.
- `pthread_barrier_wait` returns 0 for every arriver (no
  `PTHREAD_BARRIER_SERIAL_THREAD` designation, v1).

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

## VM verification pending

Contracts established under aixemu or from the reference headers only.
Verify with probes on the AIX VM when it is back (`vm/remote.sh`; setup in
`vm/README.md`):

1. r13 stability across kernel calls on real AIX: run
   `tests/aixemu/progs/r13.c` on the VM.
2. `__pth_init`/`__pthread` crt0 hook semantics: run a `-lpthreads` program
   on the VM with `LIBPATH` pointing at our `libc.a` + `libpthreads.a`;
   confirm the hook fires and nothing else is needed from it
   (docs/abi/crt0-64.md; the contracts are *(assumed)*).
3. Default thread stack size vs AIX's real default (ours: `TD_STACK`,
   256 KiB); adjust if measured different.
4. Run `build/runtime/threads` on the VM with `LIBPATH` (HANDOFF TODO 1's
   "run it on the VM with LIBPATH").
5. The static-init mutex lock-word-zero assumption: a
   `PTHREAD_MUTEX_INITIALIZER` mutex is treated as ready-and-unlocked
   because the initializer sets only the flag word (`[1]` = 2) and leaves
   the live lock word (ours: the low-addressed half of word[2]) zero;
   confirm a statically initialised mutex locks and unlocks on real AIX
   (the flag words are measured-from-headers, not yet
   behaviour-verified).
6. Big-endian cond-seq and pipe/poll timing: the cond sequence word (the
   4-byte low-addressed half of word[5], so the futex end reads the bytes
   the writer updates on big-endian) and the futex-over-pipes wake path
   (waiters block reading their per-thread pipe; poll supplies the timed
   waits) are aixemu/qemu-measured; re-check wakeup correctness and timing
   behaviour on real AIX.
