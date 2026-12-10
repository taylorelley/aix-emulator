# Handoff: state of the project and what to do next

For an agent picking this up with access to both repositories:

- `taylorelley/aix-emulator` (public, this repo): clean-room OSS code only.
- `taylorelley/aix-emulator-private` (private): IBM AIX 7.2 TL4 SP2 reference
  material. It is checked out as `private/` inside this repo, which ignores it.

Read `README.md`, `docs/PLAN.md` (phases and checkboxes), `docs/PROVENANCE.md`
(the clean-room rules) and `libc/README.md` first.

## Hard rules

1. **Nothing IBM-derived enters this repo.** That covers ISOs, `.bff` files,
   IBM libraries, binaries, headers, disassembly and decompiled code. Only
   interface facts may be committed: symbol names, constants, struct layouts
   and observed behaviour. Record each fact in `docs/abi/*.md` or
   `*/abi/*.facts`, following `docs/PROVENANCE.md`.
2. **Do not decompile or disassemble IBM code to write ours.** You may measure
   layouts with `tools/abicheck.py`, list exports, and run probes on the AIX
   VM.
3. **IBM material goes in `private/`**, committed and pushed to the private
   repo if it should travel. `private/vm/`, which holds the disk images and
   the SSH key, is never pushed anywhere.
4. **Never modify or push `build/qemu-aix`.** It is a checkout of
   spuhpointer/qemu pinned by `vm/build-qemu.sh`.
5. **Commits:** use the repo-local identity
   `git -c user.name=Taylor -c user.email=<owner email>`. Ask the owner for the
   email; do not send it to any other service. End each message with the
   session's attribution lines.

## Setting up a new machine

```sh
git clone https://github.com/taylorelley/aix-emulator.git aix && cd aix
git clone https://github.com/taylorelley/aix-emulator-private.git private
cat private/packages/bos.parts/bos.* > private/packages/bos
(cd private/packages && sha256sum -c bos.parts/SHA256)

tools/build-binutils.sh          # AIX-target binutils -> build/toolchain
tools/build-binutils-linux.sh    # for aixemu
tools/mksysroot.sh               # open sysroot -> build/sysroot
tools/mkkit.sh                   # clang-based kit -> build/aixkit
tools/build-libcxx.sh
vm/build-qemu.sh                 # QEMU fork -> build/qemu-aix/dist (qemu-ppc64 for aixemu)
tools/import-musl.sh             # musl 1.2.6 -> build/src
aixemu/build.sh
libc/build.sh                    # -> build/libc/{libc.a,libiconv.a}, build/libc/missing
```

Regression suites. All of these pass at the head of the `libpthreads`
branch (run them under `umask 002` -- the `ls -l` check depends on it):

| Command | Expected |
|---|---|
| `tools/check.sh` | all ok (ABI facts, runtime builds) |
| `tests/aixemu/run.sh` | 12 PASS (7 IBM-binary checks from `private/` + the 5 M4 probes; the open-libc probes need `build/libc`) |
| `tests/libc/run.sh` | 18 PASS (open libc; the 12 aixemu checks need `private/`) |

The AIX VM is optional and is needed only to verify facts on real AIX. It is
not in either repo. Reinstall it with `vm/README.md` and the ISOs, or copy
`private/vm/` directly from the original machine. `vm/remote.sh` runs commands
on it, and `vm/fetch-ref.sh` refreshes `private/vm-ref`.

## Where things stand

- **Phases A–C:** cross toolchain, open sysroot and kit. C and C++ programs
  built on Linux run on real AIX 7.2.
- **aixemu:** runs 64-bit XCOFF programs on Linux under qemu-ppc64. It
  supports fork/exec, signals, pipes, the AIX root overlay, and kernel threads
  over Linux clone with per-thread errno. Facts are in `docs/abi/aixemu.md`.
- **aixlibc (`libc/`):** musl 1.2.6 plus AIX glue. It provides 1,465 of the
  3,148 exports of IBM's `libc.a(shr_64.o)`, and `build/libc/missing` lists
  the rest. IBM's `ls`, `ksh93` and `make` run on it under aixemu, and on the
  real VM via `LIBPATH`. Facts are in `docs/abi/aixlibc.md`.
- **Limits:** libc is multi-threaded for the implemented pthread API (TODO
  1 below), but there is no `__thread`/TLS yet -- no
  `pthread_setspecific`/`pthread_getspecific` -- and no 32-bit libc.
  VM session 2026-12-09: 9 of the 11 runtime tests pass on real AIX
  7.2 TL4 SP2 under our open libc via `LIBPATH` (`libc`, `ctors`,
  `threads`, `headers`, `jmp`, `math`, `int128`, `net`, `args`). The two
  failures are the documented gaps above: `cxx` (pthread_setspecific /
  pthread_getspecific -- TLS keys) and `shlib` (dlopen -- M2, TODO 3).
  `LIBPATH` applies to every exec, including the test harness's own
  helpers: 32-bit tools (`sh`, `tail`) resolve `libc.a(shr.o)` and fail
  against a 64-bit-only archive (loader error 0509-152), so run the
  64-bit tests as builtins-only inline loops under `LIBPATH` (TODO 6
  covers 32-bit).

## TODO, in priority order

### 1. Open libpthreads (`libpthreads.a(shr_xpg5_64.o)`)

The goal is for threaded programs to run on aixlibc, starting with the
runtime `net` test. IBM's libpthreads depends on undocumented libc hooks, so
we ship our own.

Status: shipped and passing under aixemu (branch `libpthreads`), and VM
verification completed 2026-12-09 (docs/abi/aixlibc.md § VM verification
status): the crt0 hook chain fires on real AIX and our module's
`__pth_init`/`__pthread` resolve and are called, and the `threads` runtime
test passes on the VM under `LIBPATH`. The runtime `net` test still waits
on TODO 2 (sockets).

- [x] **Thread start.** Implement `pthread_create` in libc as a private
      export over `thread_create(0,0)` and `thread_setstate`.
      - The `tstate` layout is in `docs/abi/aixlibc.md` under *Kernel
        threads*: gpr1 = stack, gpr2 = TOC, gpr3 = argument, gpr13 = thread
        pointer, iar = entry, and `errnop_addr` pointing at a per-thread
        errno.
      - The thread exits through `thread_terminate()`.
      - Probes that already work are `tests/aixemu/progs/kthread*.c`.
- [x] **Thread pointer.** Change `__get_tp` in `libc/arch/aix/pthread_arch.h`
      to read r13 instead of returning `__aix_thread0`. Set r13 for the main
      thread at startup (`libc/src/aix/start.c`). Make `_Errno` and
      `__errno_location` return the per-thread errno.
- [x] **Wait and wake.** Implement `SYS_futex` (wait/wake only) in
      `libc/src/aix/syscall.c`.
      - Use a per-thread pipe with a waiter table keyed by address. Do not
        use `thread_tsleep`/`thread_twakeup`: their contract is not
        established (see the notes in `docs/abi/aixlibc.md`).
      - Once that works, replace the no-op `__lock`/`__unlock`/`__synccall`
        and `__clone` stubs in `libc/src/aix/thread.c` with musl's real
        implementations. Set `libc.need_locks` when the first thread is
        created.
- [x] **AIX object layouts.** Programs use AIX's `<pthread.h>` static
      initializers, whose sizes and flag words are below. Map the AIX
      objects onto musl's internals with a lazy-initialised shadow, or use
      the words directly. Measure each layout with `tools/abicheck.py` (spec
      in `libc/abi/`) before relying on it.

      | Object | Size | Static-initializer flag |
      |---|---|---|
      | mutex | 64 | word[1] = 2 |
      | cond | 48 | word[4] = 2 |
      | rwlock | 80 | word[0] = 2 |
      | once | 72 | word[5] = 2 |
      | barrier | 40 | |
      | spinlock | 24 | |

      `pthread_t` is an unsigned int; `pthread_attr_t` is a `void*`.
- [x] **The library module.** Build `libpthreads.a(shr_xpg5_64.o)` as a thin
      re-export of libc's private `__aixlibc_pthread_*` symbols, the same way
      `libc/iconv/shr4_64.c` builds libiconv. Take the export list from
      `private/sysroot/usr/lib/libpthreads.a` and commit names only.
- [x] **crt0 hooks.** crt0 reads `__n_pthreads` and calls `__pth_init` /
      `__pthread` when a program links pthreads. Facts are in
      `docs/abi/crt0-64.md`. The module side is shipped (our
      `libpthreads.a(shr_xpg5_64.o)` provides `__pth_init`/`__pthread`;
      `tests/aixemu/progs/pth-hooks.c` checks the import chain under
      aixemu). Verified on the VM 2026-12-09: probe `kpth-fire.c` shows the
      loader/crt0 fires `__pth_init_routine` automatically and
      unconditionally before main (args observed 0, 0x110000768, 2), and
      `pth-hooks.c` under `LIBPATH` shows our `__pth_init`/`__pthread`
      resolve and are called. Contracts in `docs/abi/aixlibc.md`.
- [x] **aixemu support.** Check that thread-directed signals
      (`thread_kill`) and exit while other threads are running behave
      correctly. Kernel threads are already implemented in `aixemu/ext.c`.
      Done: both behave correctly under aixemu, verified by
      `tests/aixemu/progs/kthread-sig.c` and `kthread-exit.c`.
- [x] **Tests.** Add a threaded runtime test (mutex, cond, join and TLS
      errno) to `tests/libc/run.sh`: done -- the `threads` runtime test is
      in the suite (13 PASS).
- [x] Run the threaded runtime test on the VM with `LIBPATH` -- done
      2026-12-09: `OK threads (counter=6 mutex=40000 once=1 cond=1
      detach=1 tls=1 reclaim=1)` under our libc via `LIBPATH` (also
      verifies the static-init flag words, big-endian cond-seq, per-thread
      errno and td reclaim on real AIX; docs/abi/aixlibc.md § VM
      verification status).

### 2. Sockets

- [x] Verify the kernel socket calls on the VM with probes -- done
      2026-12-09 (probes ksocket-basic/io/opts, krecvfrom, ksockopts);
      the verified contracts are in `docs/abi/aixlibc.md` § Sockets.
      Notable findings: connected TCP never fills the sender address (same
      through public libc `recvfrom` -- genuine AIX semantics), boolean
      getsockopt read-backs are the option number (not the stored value),
      and AIX `EADDRINUSE` is 67.
- [ ] Fix the dispatcher in `libc/src/aix/syscall.c` and aixemu's handlers to
      match what the probes show.
- [ ] Get the runtime `net` test passing under aixemu and on the VM.
      Progress 2026-12-09: the `net` test passes on the VM under our open
      libc via `LIBPATH` (VM session 2026-12-09; see *Limits* above for the
      9-of-11 headline and the `LIBPATH`/builtins-only mechanism note).

### 3. dlopen / load

- [ ] Find out how IBM's libc reaches the system loader for
      `load`/`loadbind`/`unload`/`dlopen`. Treat it as a black box: probe the
      loader callback block at `*(&errno + 16)`, whose terminate entry at +80
      is already used by `exit`. Record the contract in
      `docs/abi/aixlibc.md`.
      Progress 2026-12-09: the dlopen/load black box is mapped (probe
      kloader-dl, 13/13 -- contracts recorded in `docs/abi/aixlibc.md` §
      Loader interface: small-integer handles, constructors run on dlopen,
      `load` needs `L_LOADMEMBER` 0x100 and returns the DATA base, errno
      conventions ENOENT 2 / EACCES 13 / EINVAL 22, errno never cleared on
      success). The callback block table has ≥15 mapped entries (+0..+112,
      +80 = terminate-modules confirmed, all sharing one TOC), but walking
      past the valid region segfaults (containment pending) and the
      individual entries are not yet identified. Left unchecked until entry
      identification is done (M2).
- [ ] Replace the `dlopen` stubs in `compat.c`. Implement the matching
      callback in aixemu (`aixemu/xcoff.c` already loads modules).

### 4. Missing exports

- [ ] Use the counts in `build/libc/missing` against the 67 IBM 64-bit
      binaries in `private/` to choose the order. Next up:
      - the `__x*` locale-object variants;
      - `regcmp`/`regex`;
      - utmp/utmpx;
      - `getuinfo`;
      - the remaining security/user-database calls (returning ENOSYS or
        empty results is acceptable where behaviour is undocumented).

### 5. aixemu gaps

M4 (2026-12-09, branch `aixemu-gaps`) closed the signal / system-info /
users-groups / loader-block gaps against real AIX. The VM record is the
oracle (probes ksigctx/ksysinfo/kusers/kload0, commit 4da1b43); the
contracts are in `docs/abi/aixemu.md` and `docs/abi/aixlibc.md`, the
phase note in `docs/PLAN.md`. Per area:

- [x] **Signal delivery.** Faults now fill the guest AIX `ucontext_t`
      from the fault frame (gpr[0..31], iar, lr, msr, cr — plus ctr/xer;
      offsets per `sysroot/abi/sigcontext.facts`), carry the AIX si_code
      namespace (SEGV 50, ILL 30, TRAP 8) with the fault address at
      siginfo offset +24 (the si_pid/si_uid slots are not used for
      faults), and the default action for an unhandled fault is a real
      death by signal (the aixemu report line is kept for debugging,
      then SIG_DFL + re-raise; a waiting parent sees WIFSIGNALED).
      Non-fault delivery (kill/raise/pthread_kill) is byte-identical.
- [x] **sigaltstack.** Fixed: the ENOMEM was a `stack_t` field-order
      mismatch — AIX is ss_sp@0/ss_size@8/ss_flags@16 (40 B), Linux
      ppc64 is ss_sp@0/ss_flags@8/ss_size@16 — converted at the
      kernel-call boundary. SA_ONSTACK delivery works.
- [x] **Public `sigaction()`.** Wired for aixlibc guests: a
      `SYS_rt_sigaction` case in `libc/src/aix/syscall.c` converts
      musl's request into the `_sigaction` kernel call (musl's 32-byte
      k_sigaction layout; 8-byte mask crossing; SA_RESTORER stripped).
      Probe: `tests/aixemu/progs/ksigpub.c`.
- [x] **Low-memory extent.** The readable window is now 0x0–0x2000000
      (32 MiB; AIX shows reads succeeding ≥ 16 MiB). Zero-filled, with a
      fallback to the old 128 KB page-0 window on mapping collision.
- [x] **_system_configuration / uname / sysconfig.** The ~25 nonzero VM
      words are static defaults (clock words stay computed: Xint/Xfrac
      1/1 under qemu's ns mftb); uname: machine `000000000000`,
      nodename/gethostname `aixemu` with an `AIXEMU_NODENAME` override —
      the Linux hostname is never read; `sysconfig`/`read_sysconfig`
      implement the observed shapes (IBM libc's init read_sysconfig no
      longer ENOSYSes).
- [x] **users/groups.** Built-in minimal AIX-format database in aixlibc
      (`libc/src/aix/users.c`): root → `/` + `/usr/bin/ksh`, gid 0 →
      `system`/`!`, negative lookups NULL + errno 3; the six musl
      passwd/group readers are dropped from the build; host files are
      never read (anti-leak proven with a poisoned `AIXEMU_ROOT`). The
      `socket(1, 80001, ...)` noise was musl's `__nscd_query` — gone.
- [ ] **Known gaps (deferred, documented):**
  - `initgroups`/`getgrouplist` still walk the host's `/etc/group`
    (musl code); `getusershell` family reads the host's `/etc/shells`.
    Deferred — implement over the built-in table when a consumer
    appears (the AIX root group list is not derivable from the ruled
    data, and `initgroups` ends in a `setgroups` kernel call).
  - `dlopen` for IBM-libc guests: advances past loader callbacks +16
    (check, 0 = proceed) and +0 (the runtime load — `load()` itself
    works fully) but dies in the post-load callbacks (+72/+104/+24, a
    loadquery-style doubling loop ending ENOMEM). Bounded gap; the
    evidence is in `docs/abi/aixemu.md` § User-space loader block, and
    probes `tests/aixemu/progs/kload0.c` and `klbc.c` reproduce it
    (run with `AIXEMU_TRACE=1` for the callback trace).
    dlopen(nonexistent) ends ENOSYS under aixemu vs AIX's ENOENT.
  - `load_module`'s `parse()` still `die`s on a malformed runtime XCOFF
    (a corrupt runtime load crashes the loader instead of erroring —
    v1 edge).
  - `sysconf` processor counts are host-derived (ruling 6 — harmless).
- [ ] C++ static constructors: the runtime `ctors` test fails under aixemu
      with any libc. The likely cause is module init/term ordering in the
      exec initialisation routine.
- [ ] Optional: increase the coverage of the IBM command set under aixemu
      (run more binaries from `private/` and fix what breaks).

### 6. 32-bit libc (`libc.a(shr.o)`)

- [ ] Build musl for `powerpc-ibm-aix` with 32-bit layouts. This needs a
      32-bit sysroot ABI pass, because most layouts differ from 64-bit.
- [ ] Needed so that 32-bit IBM tools (`echo`, `head`, `cat`) work under
      `LIBPATH` on the VM and under aixemu, which would also need 32-bit
      support (qemu-ppc).

## Working notes

- `libc/build.sh --probe` compiles without linking, which is a quick way to
  check for errors.
- Override a musl file by putting a copy at the same path under `libc/src/`.
  For AIX-only code use `libc/src/aix/`. To replace several musl files at
  once (users/groups), drop them from the build list instead -- see
  `libc/build.sh` and `libc/README.md`. Source edits to musl go through
  `libc/patch-stage.py` (EDITS list).
- If a kernel function is re-exported without the `syscall3264` class, the
  loader treats it as data and the program jumps to 0.
- A fact counts as verified only after a probe on the VM. Mark unverified
  contracts *(assumed)* in the docs.
- Commit at each working checkpoint, with the suites green.
