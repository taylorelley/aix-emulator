# aixkit plan and to-do list

Goal: an open-source toolchain and sysroot that builds working 64-bit AIX
programs on Linux, derived clean-room from public documentation, permissively
licensed open-source projects, and measured interface facts from licensed AIX
media (see `PROVENANCE.md`).

Last updated: 2026-12-07.

## Status

| Area | State |
|---|---|
| Format tools (ISO, installp, BFF, AIX archives, XCOFF, inventories) | Done |
| Private reference sysroot (`tools/mkref.sh`) | Done; links confined to the tree |
| Toolchain wrapper (`aix-cc`, `aix-c++`, `aix-ld`, binutils) | Done: libpath, sysroot search, `-bcdtors` emulation |
| Program entry `crt0_64.o` | Written to the documented contract; **not run yet** |
| libc / libpthreads link stubs | Done; link interface identical to IBM's (4 linktests) |
| Kernel millicode (absolute `XO` symbols) | Done |
| libc static members | `string_64.o`, `setjmp_64.o` done; others missing |
| Headers (musl 1.2.6 + AIX overlay + facts) | First pass done: 47/47 core, 165/169 types, `struct stat` exact, macros 1814 -> 7 differences |
| libm, compiler runtime (`libgcc`, `libgcc_s`) | Empty placeholders |
| AIX test VM (QEMU pseries) | BOS install finishing; **no programs run yet** |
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
- [ ] Finish the install; boot from `hdisk0` (`vm/run.sh disk`)
- [ ] If the boot hangs at `fsck64`, apply the maintenance-mode workaround and
      record it in `vm/`
- [ ] Check first-boot device configuration: disk, console, `ent0` virtual
      Ethernet (the install reported generic virtual-device filesets missing)
- [ ] Configure networking (QEMU user net) and sshd; key-based login; host
      port 2222
- [ ] `vm/test.sh`: build tests, copy to the VM, run them, collect results
- [ ] Run `tests/runtime` (args/exit status, libc, ctors, threads, headers, setjmp)
- [ ] Fix whatever fails; update `docs/abi/crt0-64.md` with verified facts
- [ ] Find out whether IBM's toolchain links `libpthreads.a(init_64.o)`; verify
      that `__pth_init_routine` actually runs
- [ ] Snapshot the clean VM disk (qcow2 backing file) so tests run against a
      disposable overlay

### Phase 2: C runtime
- [ ] libm: build `libm.a` (static, as on AIX) from musl `src/math` (MIT);
      check against `math.h` declarations (271 currently missing)
- [ ] Compiler runtime: build compiler-rt builtins for `powerpc64-ibm-aix`
      as `libgcc.a`, or switch the driver to `-rtlib=compiler-rt`
- [ ] Remaining libc static members: `fstab_64`, `itrunc_64`, `longjmp_64`
      (already covered by setjmp?), `vsaveres_64`; confirm what clang emits
      calls to (e.g. `_savegpr*` / vector save/restore)
- [ ] Missing libc functions with simple open implementations (`llabs`, ...);
      run `tools/declcheck.py` and sort the 560 "missing" into: provide in a
      static member / AIX lacks it (hide behind a feature macro) / Linux-only
- [ ] Resolve the 7 remaining macro differences (`RES_*` in resolv.h)
- [ ] Measure `PTHREAD_*_INITIALIZER` byte patterns and match them in
      `pthread.h`
- [ ] Struct layout pass beyond `stat`: `dirent`, `sockaddr*` (AIX `sa_len`),
      `sigaction`, `siginfo_t`, `ucontext`, `termios`, `rlimit`, `tm`, `utsname`,
      `passwd`/`group`, `iovec`, `msghdr`, `timeval`, `pollfd`, `statvfs`
- [ ] Generate struct specs automatically (all musl structs x all members)
- [ ] Hide declarations that AIX lacks rather than fail at link time (decide
      policy)
- [ ] More libraries: export lists and stubs for libcrypt, libdl/`dlopen` (in
      libc?), librt, libiconv, libodm, libperfstat; extend `mkref.sh` filesets
- [ ] Confirm the libc 64-bit static member set from a full base `libc.a`
      (only update members are on TL4 media)

### Phase 3: Breadth
- [ ] C++: libc++/libc++abi/libunwind for AIX (or link IBM's on target);
      exceptions with XCOFF unwind tables
- [ ] Port and test real packages on the VM: zlib, a small autoconf project,
      Lua, sqlite
- [ ] `aix-ld`: skip the discovery link when no input can contain constructors
- [ ] Shared libraries built with aixkit (`-shared`, `-bE`, `-bM:SRE`) loaded
      and run on AIX
- [ ] Gather more facts: `/usr/include/sys/*` specifics (ODM, perfstat, WLM)
- [ ] Check against an independent source wherever possible (Go x/sys/unix,
      Rust libc)

### Phase 4: Packaging and process
- [ ] CI: build toolchain, `tests/linktest`, ABI checks against committed
      facts (no IBM media needed), header compile tests
- [ ] Release tarball of `build/aixkit` (binutils + scripts + open sysroot)
- [ ] Documentation: user guide, how to regenerate facts, how to add a library
- [ ] Licence/provenance review of every committed facts file
- [ ] Verify download signatures (binutils, musl) with imported keys

### Housekeeping
- [ ] Disk space: the host disk is about 97% full; clean `build/src` after builds,
      and consider moving `private/vm` to another disk
- [ ] Choose a final project name (currently "aixkit")
