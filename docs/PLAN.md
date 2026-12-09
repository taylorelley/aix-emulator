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
| 32-bit (XCOFF32) | **Shipped (M5, branch `32bit`)**: libc.a(shr.o), -maix32 toolchain, aixemu32 guests; native IBM-tool proof found a libc/ABI fidelity gap (Phase 5 note) |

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
(libc imports 692 kernel symbols). The 32-bit target shipped (M5); the
Wine-for-AIX research is done (decision document in the session ledger) and
remains a research milestone (M6).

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
- [ ] AIX signal context (ucontext) for handlers that inspect/modify it
- [ ] load()/dlopen via loader callback 0 (locales, plugins)
- [ ] _system_configuration contents, read_sysconfig, uname details
- [ ] users/groups (getpwnam via AIX methods), sockets
- [ ] threads (libpthreads: thread_create etc.)
- [x] 32-bit XCOFF programs (most of /usr/bin on 7.2): 32-bit loader
      (M5: `0x01DF` parse path + qemu-ppc/aixemu32 route; IBM's own 32-bit
      binaries SIGSEGV under aixemu32 — an emulator/libc-fidelity limit,
      not an execution gap; docs/abi/aixemu.md § 32-bit)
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
- [x] 32-bit libc (shr.o) (M5: `libc/build.sh --target=powerpc-ibm-aix`;
      3394 exports = the VM's 3341-name surface + 45 private + 8 plain
      strings; native proof found a main-argc fidelity gap — docs/abi/
      aixlibc.md § Native proof, HANDOFF TODO 6)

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
  (`libc.need_locks`); `__clone` hook completed. `__synccall` remains a
  stub that runs the function on the calling thread only.
- pthread mutex/once/spinlock/cond/rwlock/barrier directly on the AIX
  object words: static-initializer flag word 2 (from the headers; that
  AIX's own objects behave this way is *(assumed)* beyond the once flag
  word, see docs/abi/aixlibc.md § Pthread object layouts), live state in the other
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

### Phase note: 32-bit target (M5, branch `32bit`, 2026-12-10)

What shipped (tasks 0-6; facts in `docs/abi/abi32.md`, `docs/abi/crt0-32.md`,
`docs/abi/aixemu.md` § 32-bit guests, `docs/abi/aixlibc.md` § 32-bit):

- **Route ruling (1):** a separate binary pair — `qemu-ppc` (the qemu
  fork's ppc-linux-user) + `aixemu32-loader`, with width dispatch (the 64-bit
  loader execs aixemu32 for 0x01DF guests and vice versa). The in-process
  route was an unmeasured experiment and was not bet on.
- **Codegen baseline ruling (A, after the blocker):** clang's default 32-bit
  codegen emits isel (ISA 2.06+), which qemu-ppc's 32-bit CPUs (604/740/750,
  all pre-isel Book-A) cannot execute; `-mcpu=604` (pre-isel Book-A) is
  applied to the 32-bit libc, the kit's 32-bit crt0 and every guest build
  (mkkit reads the baseline from the config, so they cannot drift). The ABI
  (names/classes/3341 surface) is unaffected; the baseline runs on real 604
  hardware, modern POWER (backward compat) and qemu-ppc. `-cpu e500mc`
  measured NOT viable (Book-E lacks Book-A instructions).
- **Measured 32-bit ABI (task 0):** every layout the open headers use,
  measured on the VM (`sysroot/abi/abi32/*.spec` + `.facts`; locale/sigvec
  formalized in task 6); the SV3264 kernel-call gate passes at 32-bit;
  `_system_TB_config` holds 64-bit elements.
- **Width-conditional sysroot headers (task 1)** + **`aix-cc -maix32` +
  the 32-bit crt0 + the link-width check (task 2; GNU ld exits 0 silently
  on mixed widths — the check fires)**.
- **32-bit libc (task 3 + task 5 pieces 3/4):** `libc.a(shr.o)` — 3394
  exports = the VM's 3341-name surface + 45 private `__aixlibc_*` + 8 plain
  string names AIX does not export (clang emits plain calls; at 64-bit the
  static member `string_64.o` fills the same gap). 1688 ENOSYS + 185 empty
  stubs, *(assumed)*-marked. The 64-bit rebuild is byte-identical.
- **aixemu 32-bit (tasks 4/5 + fix round):** the 0x01DF parse path (real
  shr.o: 3341 exports/713 imports/3433 syms/16439 relocs reproduced), the
  width-specific facts (sdesc/sinfo host words, sigset/sigaction layouts,
  the width-specific kernel `sa_mask` offset — +24 at 64-bit, +12 at 32-bit,
  stat/dirent/pread64 shapes), and the 32-bit startup assembly. The 32-bit
  execution suite (`tests/aixemu/progs/exec32.sh`, 19 checks) is wired into
  `tests/aixemu/run.sh` (26 PASS); it SKIPs when the 32-bit stack is not
  built and is not in the CI build matrix.
- **VM-native proof (task 6):** our shr.o loads and runs on real AIX under
  `LIBPATH` — strict discriminator (`k32priv`, imports `__aixlibc_*`
  private symbols only our shr.o exports): the control run fails to load
  against IBM's shr.o (0509-136), the LIBPATH run executes (exit 0).

**Limits / findings (honest record):**

- **The milestone goal — IBM's `/usr/bin/{echo,head,cat}` working under
  `LIBPATH` on the VM — is PARTIALLY achieved (fix round).** The tools RUN
  natively with our shr.o (no SIGSEGV — task 5's emulator-only SIGSEGV does
  not reproduce, confirming ruling 1's prediction), and the former
  `main`-argc fidelity gap is FIXED: the 32-bit `__mod_init` path preserves
  r3-r5, and the wrapper's 48-byte frame keeps its LR save inside it (a
  32-byte frame stored the LR at the caller's r1+8 — `k32stk`/`k32mipres`
  pin the contract, wired into `exec32.sh`; under IBM's crt0 + our shr.o
  `p_xargc` and `main`'s argc agree). IBM `echo`/`head` produce correct
  output and exit 0; IBM `cat` produces the CORRECT file bytes but exits
  132 (SIGILL) after the output — a measured r13 corruption before
  `exit()` (r13=3 at the 32-bit `a_crash()` in `exit()`), which falsifies
  the M5-task-3 r13-as-thread-pointer assumption for IBM 32-bit binaries.
  Two documented follow-ups (HANDOFF TODO 6): a DEEP one — deciding how
  32-bit libc locates the current thread when r13 is not reserved is a
  32-bit TP-ABI rework, NOT a bounded change; and a SMALL one —
  `catopen`/`nl_langinfo(_NL_LOCALE_NAME)` returns "C" (catalog never
  found; does not block the file output). The 32-bit AIX `__setjmp` stub
  now has an implementation (`k32sj`/`k32sjrt` cover operations 0/2 +
  longjmp), and the public 32-bit `fgetwc`/`getwc` wrappers restore WEOF
  (a known NARROW fix: a valid U+FFFF is indistinguishable from the
  truncated WEOF in the internal 16-bit result). The 64-bit path is
  unchanged (`shr_64.o` byte-identical).
- **Under aixemu32** the same IBM binaries SIGSEGV (libc/ABI fidelity, not
  codegen) — an emulator-path limit; the kit-built 32-bit echo/head/cat
  equivalents run to exit 0 there.
- **Deferred by ruling:** 32-bit clone/threads (tstate layout unmeasured;
  clean -1 stub), full 32-bit /unix export enumeration (ruling 6), the
  in-process route (ruling 1), 32-bit C++.
- **Post-M4-integration follow-up:** guest `sigaction()` is musl's →
  ENOSYS at 32-bit (M4's sibling-branch syscall.c work + a 32-bit struct
  sigaction conversion). Pre-existing both widths: AIX real-time signals
  (SIGRTMIN 50..57) have no `a2l_tab` mapping. `k32cfg`'s
  `_system_configuration` reads back zeros under the loader's kernel
  emulation (fidelity, probe exits 0).
