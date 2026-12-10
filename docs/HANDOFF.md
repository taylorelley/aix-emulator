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
tools/import-musl.sh             # musl 1.2.6 -> build/src (libc/build.sh needs it)
libc/build.sh                    # -> build/libc/{libc.a,libiconv.a}, build/libc/missing
libc/build.sh --target=powerpc-ibm-aix   # 32-bit -> build/libc32/libc.a(shr.o)
tools/mkkit.sh                   # clang-based kit -> build/aixkit
tools/build-libcxx.sh            # libc++/libc++abi/libunwind -> build/sysroot
vm/build-qemu.sh                 # QEMU fork -> build/qemu-aix/dist (qemu-ppc64 + qemu-ppc)
aixemu/build.sh                  # aixemu-loader (64-bit) + aixemu32-loader (32-bit)
```

**Order matters for a both-width dev kit (M5):** `tools/mkkit.sh`
*recommends* `build/libc32/libc.a`: when it is present, mkkit installs the
32-bit `shr.o` into the kit sysroot's `libc.a`, so both widths resolve from
the kit. Run `libc/build.sh --target=powerpc-ibm-aix` BEFORE
`tools/mkkit.sh` for that kit. The 32-bit member is optional, not a
precondition: CI assembles no libc, so mkkit warns and produces a 64-bit-only
kit when the archive is absent. `tools/check.sh`'s runtime C++ build needs libc++
installed in `build/sysroot` — a fresh checkout must run
`tools/build-libcxx.sh` before `tools/check.sh` (the sysroot is rebuilt
without it by `tools/mksysroot.sh`).

Regression suites. All of these pass at the head of this branch (run them
under `umask 002` -- the `ls -l` check depends on it):

| Command | Expected |
|---|---|
| `tools/check.sh` | all ok (ABI facts, runtime builds; needs `tools/build-libcxx.sh` first) |
| `tests/aixemu/run.sh` | 26 PASS (7 IBM-binary checks need `private/`; the 19 32-bit checks need the 32-bit stack — `exec32.sh` SKIPs when it is absent) |
| `tests/libc/run.sh` | 32 PASS (6 open-libc checks + the 26 chained from `tests/aixemu/run.sh`; the 7 IBM-binary checks need `private/`) |
| `tests/aixemu/progs/exec32.sh` | 19 PASS (the 32-bit suite: hello + k32 probes + k32priv + the 32-bit tool equivalents; SKIPs unless `vm/build-qemu.sh` + `aixemu/build.sh` + `libc/build.sh --target=powerpc-ibm-aix` + `tools/mkkit.sh` have run — it is NOT in the CI build matrix, CI builds no emulator) |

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
  `pthread_setspecific`/`pthread_getspecific`. The 32-bit libc shipped in
  M5 (TODO 6 below): `libc.a(shr.o)` builds, aixemu runs 32-bit guests, and
  the VM-native proof loads and runs our shr.o. The measured `main`-argc
  fidelity gap is fixed: IBM's 32-bit `echo` and `head` now produce correct
  output under `LIBPATH`, and `cat` produces correct file output. `cat` still
  does not exit cleanly: IBM's binary corrupts r13 before calling `exit()`,
  which exposes the separately assumed 32-bit r13 thread-pointer contract
  (TODO 6).
  VM session 2026-12-09: 9 of the 11 runtime tests pass on real AIX
  7.2 TL4 SP2 under our open libc via `LIBPATH` (`libc`, `ctors`,
  `threads`, `headers`, `jmp`, `math`, `int128`, `net`, `args`). The two
  failures are the documented gaps above: `cxx` (pthread_setspecific /
  pthread_getspecific -- TLS keys) and `shlib` (dlopen -- M2, TODO 3).
  `LIBPATH` applies to every exec, including the test harness's own
  helpers: 32-bit tools (`sh`, `tail`) resolve `libc.a(shr.o)` and failed
  against the then 64-bit-only archive (loader error 0509-152), so the
  64-bit tests ran as builtins-only inline loops under `LIBPATH`. With
  the 32-bit archive staged, 32-bit tools now load against our shr.o
  (TODO 6); the former argc gap is fixed, and the remaining IBM-`cat`
  exit failure is the r13/thread-pointer item below.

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
      - Once that works, replace the no-op `__lock`/`__unlock` and
        `__clone` stubs in `libc/src/aix/thread.c` with real
        implementations (done). Set `libc.need_locks` when the first thread
        is created (done).
      - [ ] `__synccall` is still a v1 stub: it runs the function on the
        calling thread only, with no cross-thread synchronisation
        (`libc/src/aix/thread.c`). Fine while nothing in the build needs
        every thread to run it (setxid-style calls); revisit if one does.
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

- [ ] C++ static constructors: the runtime `ctors` test fails under aixemu
      with any libc. The likely cause is module init/term ordering in the
      exec initialisation routine.
- [ ] Optional: increase the coverage of the IBM command set under aixemu
      (run more binaries from `private/` and fix what breaks).

### 6. 32-bit libc (`libc.a(shr.o)`) — shipped in M5 (branch `32bit`, PR #7)

- [x] Build musl for `powerpc-ibm-aix` with 32-bit layouts. The 32-bit
      sysroot ABI pass happened first (M5 task 0: `docs/abi/abi32.md` +
      `sysroot/abi/abi32/*.spec` — every layout MEASURED on the VM, never
      transferred from 64-bit), then the width-conditional headers (task 1),
      `aix-cc -maix32` + the 32-bit crt0 + the link-width check (task 2,
      `docs/abi/crt0-32.md`), and `libc/build.sh --target=powerpc-ibm-aix`
      (task 3: musl `arch/powerpc` + `libc/arch/aix32/`; 827 files, 0
      failures; `libc.a(shr.o)` = 3394 exports — the VM's 3341-name surface
      + 45 private `__aixlibc_*` + 8 plain string names; 1688 ENOSYS + 185
      empty stubs, *(assumed)*-marked).
- [x] 32-bit support in aixemu (ruling 1's separate-binary route):
      `qemu-ppc` (ppc-linux-user) + `aixemu32-loader` + width dispatch
      (0x01DF guests exec aixemu32). The `-mcpu=604` pre-isel Book-A
      baseline (task 5) is what makes the stack executable on qemu-ppc's
      32-bit CPUs — facts in `docs/abi/aixemu.md` § 32-bit guests.
- [x] The 32-bit suite: `tests/aixemu/progs/exec32.sh` (19 checks — hello +
      the k32 probes + k32priv + the kit-built 32-bit echo/head/cat
      equivalents), wired into `tests/aixemu/run.sh` (26 PASS). SKIPs when
      the 32-bit stack is not built; NOT in the CI build matrix (CI builds
      no emulator) — run it locally after the setup order above.
- [~] **The milestone goal — 32-bit IBM tools (`echo`, `head`, `cat`) work
      under `LIBPATH` on the VM and under aixemu — is NOT fully achieved.**
      The former `main`-argc blocker is FIXED, but IBM `cat` still exits
      abnormally after correct output. VM state after the fix round
      (AIX 7.2 TL4 SP2; strict discriminator + probes below):
      - Our shr.o LOADS and RUNS natively under `LIBPATH` — strict
        discriminator `tests/aixemu/progs/k32priv.c` (imports
        `__aixlibc_*` private symbols only our shr.o exports): control run
        fails to load against IBM's shr.o (0509-136), the LIBPATH run
        executes (exit 0). LIBPATH staging works; the run is genuinely
        ours.
      - The argc/register gap is fixed: the 32-bit `__mod_init` path now
        preserves r3-r5 across initialization, and the wrapper's frame is
        48 bytes so its LR save (40(1)) stays INSIDE it -- a 32-byte frame
        put that store at the caller's r1+8, corrupting the caller's stack
        (fix-round review finding; `k32stk` pins the no-write-above-the-
        caller's-r1 invariant, `k32mipres` the sentinel-r3 contract; both
        are wired into `exec32.sh`). Under IBM's crt0 + our shr.o `k32px`/
        `k32regs` show `p_xargc` and `main`'s argc agreeing (4 for
        `probe alpha beta gamma`).
      - IBM's `echo` and `head` now produce correct output and exit 0 under
        `LIBPATH`. IBM's `cat` produces the correct file bytes, but still
        exits 132 (illegal instruction) after the output.
      - Two 32-bit fidelity gaps found while proving the above are fixed:
        the AIX `__setjmp` stub path now has a 32-bit implementation
        (`k32sj`/`k32sjrt` cover setjmp/longjmp operations 0 and 2), and the
        public 32-bit `fgetwc`/`getwc` wrappers restore WEOF (musl's internal
        result passes through a 16-bit `wchar_t`, which turned -1 into
        0xffff; `k32fw` covers the wide read/write path). The WEOF fix is a
        known NARROW one: a valid U+FFFF character is indistinguishable from
        the truncated WEOF in the internal 16-bit result, so it too reports
        WEOF. The 64-bit path is unchanged (`shr_64.o` byte-identical).
      - REMAINING BLOCKER — a DEEP follow-up, not a bounded change (measured,
        not guessed): IBM `cat` corrupts r13 before calling `exit()`. A core
        from the final run shows r13=3 at the 32-bit `a_crash()` instruction
        in `exit()`: the M5-task-3 r13-as-thread-pointer assumption is FALSE
        for IBM's 32-bit binaries. A proper fix requires deciding how 32-bit
        libc locates the current thread when r13 is not reserved — a 32-bit
        TP-ABI rework broader than the `__mod_init` register exit state. Do
        not paper over it by weakening `exit()`'s recursive-exit check.
      - Separate SMALL follow-up (does not block the file output above):
        `catopen` finds no catalog — our
        `nl_langinfo(_NL_LOCALE_NAME)` returns "C" even after
        `setlocale(LC_ALL,"")` = en_US, so musl's catopen searches
        C/C.UTF-8 and returns -1 (IBM's finds en_US/cat.cat). IBM `cat`
        still copies the file, so this is a message-catalog fidelity gap,
        not the exit blocker.
      - Deferred by ruling (out of M5): 32-bit clone/threads (tstate layout
        unmeasured; `aixemu_clone` is a clean -1 stub), full 32-bit /unix
        export enumeration (ruling 6), in-process 32-bit route (ruling 1),
        32-bit C++. Post-M4-integration follow-up: guest `sigaction()` is
        musl's → ENOSYS at 32-bit (the `k_sigaction` path is unreachable
        from a guest; M4's sibling-branch syscall.c work + a 32-bit struct
        sigaction conversion). Pre-existing both widths: AIX real-time
        signals (SIGRTMIN 50..57) have no `a2l_tab` mapping.

## Working notes

- `libc/build.sh --probe` compiles without linking, which is a quick way to
  check for errors.
- Override a musl file by putting a copy at the same path under `libc/src/`.
  For AIX-only code use `libc/src/aix/`. Source edits to musl go through
  `libc/patch-stage.py` (EDITS list).
- If a kernel function is re-exported without the `syscall3264` class, the
  loader treats it as data and the program jumps to 0.
- A fact counts as verified only after a probe on the VM. Mark unverified
  contracts *(assumed)* in the docs.
- Commit at each working checkpoint, with the suites green.
