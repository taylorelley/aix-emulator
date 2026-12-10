# aixkit plan and to-do list

Goal: an open-source toolchain and sysroot that builds working 64-bit AIX
programs on Linux, derived clean-room from public documentation, permissively
licensed open-source projects, and measured interface facts from licensed AIX
media (see `PROVENANCE.md`).

Last updated: 2026-12-09.

## Status

| Area | State |
|---|---|
| Format tools (ISO, installp, BFF, AIX archives, XCOFF, inventories) | Done |
| Private reference sysroot (`tools/mkref.sh`) | Done; links confined to the tree |
| Toolchain wrapper (`aix-cc`, `aix-c++`, `aix-ld`, binutils) | Done: libpath, sysroot search, `-bcdtors` emulation |
| Program entry `crt0_64.o` | **Verified on AIX 7.2** (args, env, exit status, libc init) |
| libc / libpthreads link stubs | Done; link interface identical to IBM's (4 linktests) |
| Kernel millicode (absolute `XO` symbols) | Done |
| libc static members | `string_64.o`, `setjmp_64.o` done; others missing |
| Headers (musl 1.2.6 + AIX overlay + facts) | First pass done: 47/47 core, 165/169 types, `struct stat` exact, macros 1814 -> 7 differences |
| libm, compiler runtime | libm (musl), compiler-rt builtins; verified on AIX |
| AIX test VM (QEMU pseries) | **Running** (patched QEMU, SSH); `vm/test.sh` runtime suite passes |
| 32-bit (XCOFF32) | Not started |

## Phases

### Phase 1: Prove it runs (current)
Run the runtime tests on the AIX VM. Everything so far is verified only at
link time; this is the first test of crt0, `__rtinit` constructors, the pthread
init path, millicode calls, setjmp and the headers' ABI.

### Phase 2: Complete the C runtime
libm, compiler runtime builtins, remaining static libc members, the remaining
header differences, and more shared libraries (libcrypt, libdl, ...).

### Phase 3: Breadth and confidence
Run the conformance tools across more headers and libraries, port real-world
packages (e.g. zlib, a small autoconf project, Lua) and run their test suites on
the VM, and add C++ (libc++/libc++abi).

### Phase 4: Packaging
Installable toolchain releases, documentation, CI that runs linktests and ABI
checks (VM tests optional/manual), licence review of committed facts.

### Phase 5 (optional)
32-bit target; "Wine for AIX" research using the `/unix` import boundary
(libc imports 692 kernel symbols).

## To-do

### Phase 1: VM and runtime verification
- [x] Finish the install; boot from `hdisk0` (needs patched QEMU, see vm/README.md)
- [x] Boot hung at LED 0554 (fsck64): replaced /sbin/helpers/jfs2/fsck64 with
      `exit 0` from maintenance mode (shell before mounting; original kept as
      fsck64.aixkit-orig); see vm/README.md
- [x] Check first-boot device configuration: disk, console, `ent0` OK
- [x] Configure networking (QEMU user net) and sshd; key-based login; host
      port 2222
- [x] `vm/test.sh`: build tests, copy to the VM, run them, collect results
- [x] Run `tests/runtime`: all pass on AIX 7.2 (args/exit status, libc, ctors,
      threads, headers, setjmp, math, int128)
- [ ] Fix whatever fails; update `docs/abi/crt0-64.md` with verified facts
- [x] Find out whether IBM's toolchain links `libpthreads.a(init_64.o)`; verify
      that `__pth_init_routine` actually runs -- verified 2026-12-09 on the
      VM (probes kpth-fire.c, pth-hooks.c; see the VM verification session
      phase note below)
- [ ] Snapshot the clean VM disk (qcow2 backing file) so tests run against a
      disposable overlay

### Phase 2: C runtime
- [x] libm: static `libm.a` from musl `src/math` + `src/complex`, AIX fenv
      (math.h/complex.h/fenv.h fully provided)
- [x] Compiler runtime: compiler-rt 18.1.8 builtins as `libgcc.a`
- [ ] Remaining libc static members: `fstab_64`, `itrunc_64`, `longjmp_64`
      (already covered by setjmp?), `vsaveres_64`; confirm what clang emits
      calls to (e.g. `_savegpr*` / vector save/restore)
- [x] Declared-but-missing functions resolved: llabs as a static member;
      libc dl_64/cthread_64/uchar_64, libiconv.a(shr4_64.o), libbsd.a(shr_64.o)
      stubs added; the 141 functions AIX does not provide are undeclared
      (sysroot/include-aix/UNDECLARE, tools/undeclare.py); check.sh fails on
      any new one
- [ ] Resolve the 7 remaining macro differences (`RES_*` in resolv.h)
- [x] musl hook functions mapped to AIX: assert -> __assert_c99, SIGRTMIN/MAX
      constants, FLT_ROUNDS -> fp_read_rnd (only GNU-only stdio_ext/cpuset remain)
- [ ] Kernel-facing structs left at musl layout (use AIX-internal types):
      ifaddr, rtentry, arpreq, ifreq
- [x] Measure `PTHREAD_*_INITIALIZER` byte patterns and match them in
      `pthread.h` (tools/initcheck.py, 4/4)
- [x] Struct layout pass (tools/structscan.py, structgen.py, structfacts.py):
      40 named structs differed; 31 now AIX layout (sockaddr family, dirent,
      sigaction, termios, tm, utsname, addrinfo, flock, lconv, sigevent, IPC...)
- [ ] Remaining struct differences: acct, aiocb, ar_hdr, ip_timestamp,
      __res_state, seminfo, sigcontext, statfs (needs fsid64_t), sysinfo
- [x] Typedef'd structs and common types (sysroot/abi/typedefs.spec, 52/54):
      siginfo_t (flat AIX fields), stack_t, fd_set, glob_t, regex_t, wordexp_t,
      posix_spawn*_t, sem_t (int), fpos_t (long), msghdr, cmsghdr, rusage
- [ ] ucontext_t / mcontext_t (AIX embeds struct __jmpbuf; hand work)
- [x] Hide declarations that AIX lacks (undeclare: compile error, as on AIX)
- [ ] More libraries: export lists and stubs for libcrypt, libdl/`dlopen` (in
      libc?), librt, libiconv, libodm, libperfstat; extend `mkref.sh` filesets
- [x] Complete libc.a from the installed VM (vm/fetch-ref.sh): 8 shared and
      44 static 64-bit members; static members we implement: string, setjmp,
      llabs (others are XL-compiler helpers or duplicate libm)

### Phase 3: Breadth
- [x] C++: LLVM 18.1.8 libc++/libc++abi/libunwind built static for AIX
      (tools/build-libcxx.sh); exceptions work on AIX (traceback-table
      unwinding). AIX's own libc++.rte 16.1 is unusable with clang (no
      __xlcxx_personality_v1). Needed: sys/debug.h, sys/localedef.h,
      sys/pseg.h, AIX sigcontext/ucontext/__extctx, _IS* masks, integer NULL
      in C++, features.h exposing POSIX under __STRICT_ANSI__, and two GNU ld
      fixes (tools/patches)
- [x] Port and test real packages on the VM (tests/ports): zlib 1.4 (example,
      minigzip, 2 MB round trip), Lua 5.4.9 (official suite: final OK), SQLite
      3.55.0 autosetup cross-configure (WAL, 100k rows, integrity_check ok)
- [x] GNU autoconf + gnulib project: GNU hello 2.12.3 cross-configured and run
      on AIX (needed AIX's public FILE fields/_IO* flags and procinfo.h, which
      gnulib uses on AIX; GNU-only extern variables undeclared)
- [x] Sockets: tests/runtime/net.c (loopback TCP, getaddrinfo, poll) on AIX
- [ ] More ports: a C++ project, OpenSSL/curl, a threaded server
- [ ] `aix-ld`: skip the discovery link when no input can contain constructors
- [x] Shared libraries built with aixkit (`-shared`, archive member
      shr_64.o) imported at load time and via dlopen(RTLD_MEMBER) on AIX, with
      library constructors (tests/runtime/shlib)
- [ ] C++ across shared libraries: libc++ is static per module; a shared libc++
      (under a name that does not clash with AIX's /usr/lib/libc++.a) is needed
      for exceptions/RTTI across module boundaries
- [ ] Gather more facts: `/usr/include/sys/*` specifics (ODM, perfstat, WLM)
- [ ] Check against an independent source wherever possible (Go x/sys/unix,
      Rust libc)

### Phase 4: Packaging and process
- [x] CI (.github/workflows/ci.yml): builds binutils (patched), sysroot,
      kit, libc++ from scratch; tools/check.sh verifies all committed facts,
      header compiles, declarations, runtime test build
- [ ] Release tarball of `build/aixkit` (binutils + scripts + open sysroot)
- [ ] Documentation: user guide, how to regenerate facts, how to add a library
- [ ] Licence/provenance review of every committed facts file
- [ ] Verify download signatures (binutils, musl) with imported keys

### Housekeeping
- [ ] Disk space: the host disk is about 97% full; clean `build/src` after builds,
      and consider moving `private/vm` to another disk
- [ ] Choose a final project name (currently "aixkit")

## Phase C: run existing AIX binaries on Linux (aixemu)

`aixemu/` loads unmodified 64-bit XCOFF programs plus the user's own IBM
libraries (libc.a etc. from their AIX system, kept in private/) into a
Linux ppc64 ELFv1 loader running under qemu-ppc64, and implements the AIX
kernel interface (/unix imports) on Linux. Facts: docs/abi/aixemu.md.

- [x] XCOFF64 loader: big-archive members, loader relocations, imports,
      re-exports; IBM programs at their linked addresses
- [x] Kernel-call dispatch with named reporting of unimplemented calls
- [x] errno block, user-space loader block/callbacks, r19 init, millicode, page 0
- [x] Clock (time base conversion), files/dirs (statx, getdirent, open, ...)
- [x] IBM `ls` (incl. `-l`), IBM `ksh93` builtins, aixkit-built programs
- [x] fork/exec (exec of XCOFF re-enters aixemu; Linux programs run natively),
      waitpid, signals (sigaction/sigprocmask/kill/itimer), pipes (socketpair)
- [x] AIX root overlay (AIXEMU_ROOT): AIX system files such as /usr/ccs/lib/aix.mk
- [x] IBM ksh93 running pipelines/AIX and Linux commands; IBM make
- [x] AIX signal context (ucontext) for handlers that inspect/modify it
      (M4: real ucontext fill with handler edits copied back, AIX
      si_code/siginfo, default death by
      signal, sigaltstack fix, public sigaction, 32 MiB low memory --
      see the M4 phase note)
- [ ] load()/dlopen via loader callback 0 (locales, plugins)
      (M4 partial: cb+0 = the runtime load -- load() works for IBM-libc
      guests; cb+16 identified as a check whose 0 proceeds. Full dlopen
      still dies in the unidentified post-load callbacks -- bounded gap,
      M4 phase note)
- [x] _system_configuration contents, read_sysconfig, uname details
      (M4: VM word table, uname policy + AIXEMU_NODENAME, the observed
      sysconfig/read_sysconfig shapes)
- [ ] users/groups (getpwnam via AIX methods), sockets
      (M4 partial: users/groups now a built-in AIX-format database in
      aixlibc -- no host leakage; initgroups/getgrouplist/getusershell
      still host-file paths, deferred. Sockets remain open)
- [ ] threads (libpthreads: thread_create etc.)
- [ ] 32-bit XCOFF programs (most of /usr/bin on 7.2): 32-bit loader
- [ ] Static constructors of loaded modules (tests/runtime ctors fails under
      aixemu with IBM's libc and aixlibc alike)

See docs/HANDOFF.md for setup on a new machine and the detailed TODO.

## Phase D: open-source libc (aixlibc)

`libc/` builds a replacement `libc.a(shr_64.o)` from musl 1.2.6 plus AIX glue,
so AIX programs run with no IBM files. Facts: docs/abi/aixlibc.md.

- [x] musl compiled against the AIX-layout headers; kernel boundary through
      AIX /unix imports; 574 kernel calls re-exported as on AIX
- [x] AIX FILE/_iob over musl streams; __filbuf/__flsbuf for inline getc/putc
- [x] __lc_ctype/__lc_charmap data for inline ctype/MB_CUR_MAX macros
- [x] __setjmp table for IBM's static setjmp/longjmp stubs
- [x] AIX locale numbering, nl_langinfo items, strftime %sD/%sT
- [x] Large-file/64 names, stat64x, users (getpwuid etc.), BSD signals,
      atomics, FP control, AIX security/user-database stubs
- [x] libiconv.a(shr4_64.o) over libc's iconv
- [x] IBM ls, ksh93, make and runtime tests pass on it (tests/libc/run.sh)
- [x] Kernel thread interface established on AIX (thread_create,
      thread_setstate, errnop, r13); aixemu implements it on Linux clone,
      with reentrant kernel-call stubs and per-thread errno
- [x] Threads: open libpthreads.a(shr_xpg5_64.o) on that interface, AIX
      object layouts (flag word 2 in static initializers), futex-style
      wait/wake over per-thread pipes, real libc locks (see the phase
      notes below; VM-verified 2026-12-09)
- [ ] dlopen/load through the system loader callback
- [x] Sockets: verify the kernel socket-call contracts on AIX (done
      2026-12-09, probes ksocket-*/krecvfrom/ksockopts; contracts in
      docs/abi/aixlibc.md § Sockets)
- [ ] Remaining exports by usage (build/libc/missing): __x* locale-object
      calls, regcmp/regex, utmp, getuinfo, ...
- [x] Run aixlibc on the AIX VM itself (LIBPATH): kit-built runtime tests and
      IBM ls, ksh93, make work on real AIX 7.2 with it
- [ ] 32-bit libc (shr.o)

### Phase note: open libpthreads (2026-12-09, branch `libpthreads`)

What shipped (all verified under aixemu; the runtime `threads` test --
mutex, cond, join, detach, TLS errno -- passes and is in
`tests/libc/run.sh`, 13 PASS):

- Kernel-thread pthreads: `pthread_create/join/detach/exit/self/equal`
  over `thread_create(0,0)` + `thread_setstate` with the measured tstate
  layout (docs/abi/aixlibc.md § Kernel threads); public `pthread_t` is the
  kernel thread id.
- r13 as the thread pointer (the td behind it), set for every thread at
  create and for the main thread at startup; `_Errno`/`__errno_location`
  return the per-thread errno cell the kernel writes through
  `errnop_addr`.
- `SYS_futex` (wait/wake) over per-thread pipes with a waiter table keyed
  by address; real LL/SC libc locks taken from the first thread create
  (`libc.need_locks`); `__synccall`/`__clone` hooks completed.
- pthread mutex/once/spinlock/cond/rwlock/barrier directly on the AIX
  object words: static-initializer flag word 2, live state in the other
  words, 4-byte lock/seq words so the futex end agrees on either
  endianness (big-endian measured).
- `libpthreads.a(shr_xpg5_64.o)` as a thin re-export module of libc's
  private `__aixlibc_pthread_*` symbols (the libiconv pattern), plus the
  crt0 hook symbols `__pth_init`/`__pthread` -- their contracts
  *(assumed)* until seen to fire on the VM.
- aixemu: thread-directed signals (`thread_kill` via tgkill to the
  thread's Linux tid) and exit while other threads run (the kernel's
  `_exit` is Linux `exit_group`, so `exit(3)` with four threads spinning
  ends the process with status 3) verified with probes
  (tests/aixemu/progs/kthread-sig.c, kthread-exit.c).

Deferred at the time: VM verification -- r13 across kernel calls on real
AIX, the crt0 `__pth_init`/`__pthread` hook chain, the default thread stack
size vs AIX's, and running the `threads` runtime test on the VM with
LIBPATH. **All four were verified in the 2026-12-09 VM session -- see the
next phase note and docs/abi/aixlibc.md § VM verification status.** Not
provided in v1: `pthread_setspecific`/`getspecific` and `__thread`/TLS (no
`__tls_get_addr`), `pthread_kill`, cancellation.

### Phase note: VM verification session (2026-12-09)

The AIX VM was rebuilt from the owner's ISOs and used to run a
verification battery of probes (`tests/aixemu/progs/`, via `vm/remote.sh`).
Everything below is observed on AIX 7.2 TL4 SP2 and recorded in
`docs/abi/aixlibc.md`:

- **Socket kernel-call contracts verified** (ksocket-basic/io/opts,
  krecvfrom, ksockopts): connext/accept1/ngetsockname behave as the BSD
  calls (accept1 fills sockaddr+len; ngetsockname/ngetpeername fill full
  addresses); `_enrecvfrom(fd, buf, len, flags, from, fromlen)` layout
  correct; connected TCP NEVER fills the sender address (same through
  public libc `recvfrom` -- genuine AIX semantics), unconnected UDP fills
  it (raw sets `sin_len`=16, public libc leaves 0); `fromlen` honoured as
  in-capacity; boolean getsockopt read-backs are the option number, not the
  stored value (public libc does not transform -- our pass-through is
  correct); `EADDRINUSE` 67; SO_REUSEADDR/REUSEPORT do NOT permit two live
  binds to one port. New general fact: successful kernel calls never clear
  errno.
- **Threads verified under our libc on the VM** via `LIBPATH`: the
  `threads` runtime test passes (`OK threads (counter=6 mutex=40000
  once=1 cond=1 detach=1 tls=1 reclaim=1)`) -- static-init flag words,
  big-endian cond-seq and pipe/poll futex timing, per-thread errno and td
  reclaim all confirmed on real AIX, and the `__n_pthreads` re-export
  resolves under the real loader. r13 confirmed stable across kernel calls
  (main-thread sentinel `0xbadc0ffee0ddf00d`); the kernel writes a
  thread's errno through `errnop_addr` unconditionally (NULL -> SIGSEGV on
  AIX). The crt0 hook chain fires automatically at startup (probe
  kpth-fire; args observed 0, 0x110000768, 2) and our module's
  `__pth_init`/`__pthread` are called (probe pth-hooks). Default pthread
  stack measured (probe kstack): AIX default attr 196608 (192 KiB),
  NULL-attr thread 198792 via `pthread_getattr_np`; our `TD_STACK` 262144
  is larger (safe direction).
- **Loader black box mapped** (probe kloader-dl, 13/13): dlopen returns a
  small-integer handle and runs module constructors; dlerror is one-shot
  with catalog messages; errno ENOENT 2 / EACCES 13 / EINVAL 22; `load`
  requires `L_LOADMEMBER` 0x100 and returns the module DATA base;
  `loadbind`/`unload` r=0; `loadquery` lists modules with textorg/dataorg;
  `/unix` exports kload/kloadquery. The loader callback block table has
  ≥15 mapped entries (+0..+112, +80 = terminate-modules confirmed, all
  sharing one TOC); walking past the valid region segfaults.
- **What remains:** kloader-block signal containment and callback-entry
  identification (M2); the dispatcher/aixemu-handler socket fixes and the
  runtime `net` test (in flight); the RW-vs-UA storage-class question on
  `__n_pthreads` in real libpthreads.

### Phase note: M4 aixemu gaps (2026-12-09, branch `aixemu-gaps`)

Fact-gathering first (probes ksigctx/ksysinfo/kusers/kload0, committed
in 4da1b43, run UNCHANGED on the AIX 7.2 VM and under aixemu; the VM
record is the oracle, contracts the VM cannot settle are *(assumed)*),
then seven tasks. All contracts landed in `docs/abi/aixemu.md` and
`docs/abi/aixlibc.md`.

What shipped, per area:

- **Signal delivery (Area 1):** faults now carry a real AIX context —
  guest `ucontext_t` filled from the fault frame (gpr/iar/lr/msr/cr,
  offsets per sigcontext.facts), AIX si_codes (SEGV 50 / ILL 30 /
  TRAP 8), the fault address at siginfo+24 with the si_pid/si_uid slots
  left clean, and the default action is a real death by signal (the
  aixemu report line is kept, then SIG_DFL + re-raise — ruling 1).
  `sigaltstack` ENOMEM root-caused and fixed: AIX `stack_t`
  (ss_sp@0/ss_size@8/ss_flags@16, 40 B) vs Linux ppc64's field order —
  conversion at the kernel-call boundary. Public `sigaction()` wired
  (SYS_rt_sigaction case over the `_sigaction` kernel call; musl's
  32-byte k_sigaction, 8-byte mask crossing, SA_RESTORER stripped).
  Readable low memory extended to 0x0–0x2000000 (32 MiB — AIX shows
  ≥ 16 MiB; collision fallback to the old 128 KB window).
- **System information (Area 2):** the ~25 nonzero `_system_configuration`
  words from the VM dump as static defaults (clock words stay computed —
  Xint/Xfrac 1/1 under qemu's ns mftb; ruling 3), `_system_TB_config[1]`
  nonzero, uname policy (machine `000000000000`; nodename `aixemu` +
  `AIXEMU_NODENAME` override; no host-name leak — ruling 2), and the
  observed `sysconfig`/`read_sysconfig` shapes (AIX errnos).
- **users/groups (Area 3):** built-in minimal AIX-format database in
  aixlibc (`libc/src/aix/users.c`; root `/`+`/usr/bin/ksh`, gid 0
  `system`/`!`, negatives NULL + errno 3 — ruling 4), the six musl
  passwd/group readers dropped from the build, the unexplained
  `socket(1, 80001, ...)` noise identified as musl's `__nscd_query` and
  gone (ruling 7 verified). Anti-leak proven with a poisoned
  `AIXEMU_ROOT`.
- **Loader block (Area 4, exploratory — ruling 5):** cb+16 identified by
  iteration as a check/query (return 0 → proceed), cb+0 implemented as
  the runtime XCOFF load returning the data base — `load()` now works
  fully for IBM-libc guests (data base, idempotent, ENOENT; klbc probe).
  **Bounded gap:** full `dlopen` advances past +16/+0 but dies in the
  post-load callbacks (+72/+104/+24, a loadquery-style doubling loop
  ending ENOMEM) — unidentified, hypothesis list in the task report.

Gates: `libc/build.sh` clean; `tools/check.sh` rc=0; tests/aixemu 12 PASS
(the 7 original + the 5 M4 probes wired in assertion form — kload0 stays
an unwired observation tool); tests/libc 18 PASS.

Deferred (rulings / final-review triage): sysconf processor counts
(host-derived, ruling 6); block words +0/+32/+56/+64 fidelity (VM-proven
not to gate dlopen); initgroups/getgrouplist/getusershell host-file
paths; signal-fidelity minors (cr-half assumption, SIGFPE si_code
passthrough, ILL/TRAP si_addr meaning, raise()-delivered SIGTRAP/SIGFPE
keyed as faults); load_module parse() dies on malformed runtime XCOFF;
dlopen(nonexistent) ENOSYS vs AIX ENOENT.
