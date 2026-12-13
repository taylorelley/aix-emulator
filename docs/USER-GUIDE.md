# aixkit user guide

`aixkit` is an open-source toolset for building and running 64-bit AIX
software on Linux. It is built clean-room from public documentation,
permissively licensed open-source facts, and measured interface facts from
licensed AIX media (see [`PROVENANCE.md`](PROVENANCE.md)). The project name
`aixkit` is final — the owner kept it.

Three pieces make up the project:

- **The open toolchain** (`kit/`, `sysroot/`, `tools/`) builds AIX XCOFF
  executables and shared libraries on Linux with `aix-cc` / `aix-c++`, driven
  by the host clang (18+) and a patched GNU binutils 2.47 built for the AIX
  target. C and C++ programs built on Linux run on real AIX 7.2.
- **`aixemu`** (`aixemu/`) runs unmodified 64-bit AIX (XCOFF64) programs on
  Linux under `qemu-ppc64`, using the user's own AIX libraries (kept in
  `private/`) or the open `aixlibc`.
- **`aixlibc`** (`libc/`) is a replacement for IBM's `libc.a(shr_64.o)` and
  `libiconv.a(shr4_64.o)`, built from musl 1.2.6 (MIT) plus original AIX glue.
  With it, AIX programs run under `aixemu` with no IBM files at all; IBM's own
  `ls`, `ksh93` and `make` run on it as well, both under `aixemu` and on a real
  AIX 7.2 system (via `LIBPATH`).

## What it is not

`aixkit` is not a full AIX distribution and does not redistribute IBM code.
The AIX reference material (headers, libraries, kernel) lives in `private/`,
which is git-ignored and never published. Only interface *facts* — symbol
names, constant values, struct layouts, observed behaviour — cross from the
private reference into the open repo, each with a recorded source (see
[`PROVENANCE.md`](PROVENANCE.md) and [`PROVENANCE-REVIEW.md`](PROVENANCE-REVIEW.md)).

## Prerequisites

- **clang 18+** on `PATH` (the kit does not bundle clang; `aix-cc` execs the
  host clang, overridable with `AIXKIT_CLANG`).
- **python3** (the build scripts and ABI tools).
- **gcc / make** (for building GNU binutils).
- **cmake** (for building the C++ runtime, `tools/build-libcxx.sh`).
- Optional: **qemu-ppc64** (for `aixemu`; built by `vm/build-qemu.sh`) and an
  **AIX test VM** (for verifying facts on real AIX; see `vm/README.md`).

## Building

Run the build scripts from the repository root, in order. Each writes into the
git-ignored `build/` tree.

```sh
tools/build-binutils.sh        # GNU binutils 2.47, AIX target -> build/toolchain
tools/mksysroot.sh             # open sysroot -> build/sysroot
tools/import-musl.sh           # musl 1.2.6 -> build/src (and third_party/musl)
libc/build.sh                  # the runnable aixlibc -> build/libc
tools/mkkit.sh                 # relocatable toolchain -> build/aixkit
tools/build-libcxx.sh          # libc++/libc++abi/libunwind (static) into the sysroot
```

**Build order.** The sequence is dependency-driven: `mksysroot.sh` needs
`build/toolchain`;
`mkkit.sh` needs `build/toolchain` and `build/sysroot`; `build-libcxx.sh`
needs `build/sysroot` and `build/aixkit` (and re-runs `mkkit.sh` at the end to
fold the C++ libraries into the kit). `libc/build.sh` needs `build/toolchain`,
the AIX-layout headers and `libgcc.a` from `mksysroot.sh`, and the musl sources
from `import-musl.sh`. It writes only `build/libc` (used by `aixemu` through
`AIXEMU_LIB`), not `build/sysroot`, so the kit does not depend on it and it can
run before or after `mkkit.sh`.

For the C++ runtime only, `tools/build-libcxx.sh` is the step that installs
`libc++.a` / `libc++abi.a` (with `libunwind` merged) into the sysroot; clang's
AIX driver links `-lc++ -lc++abi`.

`tools/check.sh` is the offline regression gate: it verifies every committed
ABI fact against the assembled sysroot, compiles every header, checks
declarations, and builds the runtime tests. It needs no IBM media and no AIX
system. Run it under `umask 002`.

### Optional: aixemu and the VM

```sh
vm/build-qemu.sh               # QEMU fork -> build/qemu-aix (qemu-ppc64 for aixemu)
tools/build-binutils-linux.sh  # Linux-target binutils (for aixemu)
aixemu/build.sh                # the aixemu loader -> build/aixemu
```

The AIX test VM (`vm/`) is optional and is needed only to verify facts on real
AIX. It is not in either repo. Reinstall it with `vm/README.md` and the ISOs,
or copy `private/vm/` directly. `vm/remote.sh` runs commands on it, and
`vm/fetch-ref.sh` refreshes `private/vm-ref`. See [`HANDOFF.md`](HANDOFF.md)
for machine setup.

## Using it

### Build a program with the toolchain

```sh
export PATH=$PWD/build/aixkit/bin:$PATH
aix-cc hello.c -o hello                      # 64-bit AIX executable
aix-c++ -std=c++17 app.cc -o app -lpthreads  # C++, linked against libpthreads
```

`aix-cc` and `aix-c++` are clang drivers configured for the AIX target
(`build/aixkit/share/aixkit/powerpc64-ibm-aix.cfg`). `aix-ld` is a GNU `ld`
front end that adds the `-blibpath`, sysroot search, and `-bcdtors`
(static constructors/destructors) behaviour clang's AIX driver expects. The
`aix-binutil` dispatcher exposes `aix-ar`, `aix-nm`, `aix-objdump`, and the
rest of the binutils suite.

Environment overrides the drivers honour: `AIXKIT_CLANG` (host clang),
`AIXKIT_LD` (GNU ld), `AIXKIT_NM`, `AIXKIT_SYSROOT`, `AIXKIT_VERBOSE=1`.

### Run an AIX program under aixemu

`aixemu` loads an unmodified 64-bit AIX (XCOFF64) program plus the user's own
IBM libraries into a Linux ppc64 ELFv1 loader running under `qemu-ppc64`, and
implements the AIX kernel interface (`/unix` imports) on Linux.

```sh
# With the user's own IBM libraries (copied from an AIX system into private/vm-ref):
aixemu/aixemu PROGRAM [ARG]...

# With the open aixlibc (no IBM files needed):
AIXEMU_LIB=build/libc aixemu/aixemu PROGRAM [ARG]...
```

IBM's own `ls`, `ksh93` and `make` run on `aixlibc`
(`tests/libc/run.sh`). Facts `aixemu` relies on are in
[`abi/aixemu.md`](abi/aixemu.md).

### 32-bit target

The primary, verified target is 64-bit AIX (`powerpc64-ibm-aix`, XCOFF64).
32-bit AIX (`powerpc-ibm-aix`, XCOFF32) is the in-flight follow-up on the M5
milestone branch: it needs a 32-bit sysroot ABI pass (most layouts differ from
64-bit), a 32-bit `libc.a(shr.o)`, and 32-bit loader support in `aixemu`. The
compile flags `-maix32` (GCC's AIX mode) and `-q32` (IBM XL's) select the
32-bit target; on the 64-bit-only branches they are refused by `aix-cc`. Once
M5 lands, 32-bit programs build and run through the same `aix-cc` / `aixemu`
entry points. See [`HANDOFF.md`](HANDOFF.md) § TODO 6 for the open 32-bit work.

### The VM oracle

Facts are verified on a real AIX 7.2 TL4 SP2 system (a QEMU `pseries` VM) by
running probe programs (`tests/aixemu/progs/`) and recording the observed
contracts in [`abi/aixlibc.md`](abi/aixlibc.md) and [`abi/crt0-64.md`](abi/crt0-64.md).
A fact counts as verified only after a probe on the VM; contracts not confirmed
on AIX are marked *(assumed)*. The VM is the oracle for the clean-room method:
measure a layout or behaviour on AIX, record the interface fact (never the
code), and commit it in machine-checkable form. See
[`REGENERATE-FACTS.md`](REGENERATE-FACTS.md) for the full workflow.

## Project structure

| Path | What |
|---|---|
| `kit/` | toolchain wrapper sources: `aix-cc`/`aix-c++` (clang + config), `aix-ld` (GNU ld front end), binutils dispatcher |
| `sysroot/crt/` | open program entry (`crt0_64.o`) and `crti_64.o` |
| `sysroot/libs/<archive>/` | `<member>.exports` export lists → link-only stub shared members; `*.c` → static members |
| `sysroot/abi/` | ABI probe specs (`*.spec`) and measured facts (`*.facts`); `macros.facts` is the macro-value regression list |
| `sysroot/include-aix/` | the AIX header overlay (musl headers + AIX-specific declarations + measured values) |
| `libc/` | `aixlibc`: musl 1.2.6 + AIX glue; `libc/build.sh` builds the runnable `libc.a`/`libiconv.a`/`libpthreads.a` |
| `libc/abi/` | facts `aixlibc` and `libpthreads` rely on beyond the open headers |
| `aixemu/` | the XCOFF loader / kernel-interface emulator (Linux ppc64 ELFv1, freestanding) |
| `docs/abi/` | recorded interface contracts (program entry, pthread init, aixemu, aixlibc) |
| `tests/runtime/` | C runtime tests, built on Linux, run on the VM |
| `tests/aixemu/` | aixemu probes and run suite (IBM libc from `private/`) |
| `tests/libc/` | the open-libc run suite (IBM `ls`/`ksh93`/`make` + runtime tests) |
| `tests/linktest/` | link conformance: link against IBM libs and the open sysroot, require an identical loader interface |
| `tests/ports/` | real packages ported and tested on the VM (zlib, Lua, SQLite, OpenSSL, GNU hello) |
| `tools/` | format tools (ISO, installp, BFF, AIX archives, XCOFF loader sections) and build scripts |
| `vm/` | the AIX test VM scripts (QEMU `pseries`) |
| `third_party/musl/` | musl 1.2.6 import (MIT; pristine import, with AIX adaptations committed on top — see `tools/import-musl.sh`); further AIX adaptations live in `sysroot/include-aix/` and `libc/` |
| `private/` | **git-ignored** reference extracted from IBM media (`tools/mkref.sh`) |
| `build/` | git-ignored build output |

## Licence and release

The aixkit project code is MIT licensed (`LICENCE` at the repository root).
The release tarball redistributes third-party components — GNU binutils 2.47
(GPL-3.0-or-later, with libiberty statically linked), musl 1.2.6 (MIT) and
the LLVM runtime (Apache-2.0 WITH LLVM-exception) — under their own licences.
Their verbatim texts are bundled in [`third_party/licenses/`](../third_party/licenses/),
and [`NOTICE`](../NOTICE) records the attribution and the GPL source-availability
offer for the binutils binaries (where to obtain the complete corresponding
source). `tools/mktarball.sh` assembles the release archive (the kit plus
`LICENCE`, `third_party/licenses/`, `NOTICE` and a README); the final release
is built from the merged tree and published by the owner.

## Further reading

- [`HANDOFF.md`](HANDOFF.md) — machine setup, the detailed TODO, and the
  current state of each component.
- [`PLAN.md`](PLAN.md) — phases, checkboxes, and the to-do list.
- [`PROVENANCE.md`](PROVENANCE.md) — the clean-room rules.
- [`PROVENANCE-REVIEW.md`](PROVENANCE-REVIEW.md) — the per-file provenance
  review record.
- [`REGENERATE-FACTS.md`](REGENERATE-FACTS.md) — how to measure and record
  ABI facts.
- [`ADD-A-LIBRARY.md`](ADD-A-LIBRARY.md) — how to add a library to the sysroot.
- [`abi/aixemu.md`](abi/aixemu.md), [`abi/aixlibc.md`](abi/aixlibc.md),
  [`abi/crt0-64.md`](abi/crt0-64.md) — the recorded interface facts.
- `libc/README.md`, `vm/README.md` — component READMEs.