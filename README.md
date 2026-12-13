# aixkit

Open-source toolset for building 64-bit AIX software on Linux, built clean-room
from public documentation, permissively licensed open-source facts, and private
study of licensed AIX 7.2 media for interoperability. See `docs/PROVENANCE.md`
and the [`docs/USER-GUIDE.md`](docs/USER-GUIDE.md) for how to build and use it.

Status: C and C++ programs built on Linux run on AIX 7.2 (QEMU VM): the
runtime suite (tests/runtime) passes, and zlib, Lua 5.4 (official test
suite) and SQLite pass on AIX (tests/ports). See docs/PLAN.md.

## Quick start

```sh
tools/build-binutils.sh        # GNU binutils 2.47, AIX target -> build/toolchain
tools/mksysroot.sh             # open sysroot -> build/sysroot
tools/mkkit.sh                 # relocatable toolchain -> build/aixkit
tools/build-libcxx.sh          # libc++/libc++abi/libunwind (static) into the sysroot
export PATH=$PWD/build/aixkit/bin:$PATH
aix-cc hello.c -o hello        # 64-bit AIX executable
aix-c++ -std=c++17 app.cc -o app -lpthreads
```

Requires clang (18+), python3, gcc/make (for binutils), cmake (for libc++).

## Layout

| Path | What |
|---|---|
| `kit/` | toolchain wrapper sources: `aix-cc`/`aix-c++` (clang + config), `aix-ld` (GNU ld front end: libpath, sysroot search, `-bcdtors` emulation), binutils dispatcher |
| `sysroot/crt/` | open program entry (`crt0_64.o`) and `crti_64.o` |
| `sysroot/libs/<archive>/` | `<member>.exports` export lists -> link-only stub shared members; `*.c` -> static members |
| `sysroot/abi/` | ABI probe specs (`*.spec`) and measured facts (`*.facts`) |
| `docs/abi/` | recorded interface contracts (program entry, pthread init) |
| `tests/linktest/` | conformance: link each program against IBM libs and the open sysroot, require identical loader interface |
| `tools/` | format tools (ISO, installp `.toc`, BFF via bffextract, AIX archives, XCOFF loader sections, inventories) and build scripts |
| `private/` | **git-ignored** reference extracted from IBM media (`tools/mkref.sh`) |
| `build/` | git-ignored build output |

## Tools

- `tools/isofs.py` read files from ISO images
- `tools/lpptoc.py` parse installp tables of contents
- `tools/mkref.sh` build the private reference sysroot (needs `bffextract`)
- `tools/lppinv.py` links declared in fileset inventories
- `tools/chroot-links.py` keep symlinks inside an extracted tree
- `tools/bigar.py` AIX big/small archives
- `tools/xcoffdump.py` XCOFF loader section: imports, exports, import files
- `tools/extract-exports.sh` regenerate `sysroot/libs/*/*.exports`
- `tools/mkstub.py` export list -> link-only stub shared object
- `tools/abicheck.py` measure/compare type layouts and constants per sysroot

## Status and plan

See `docs/PLAN.md` for current status, phases and the to-do list, and
`docs/USER-GUIDE.md` for building and using the toolchain. The 64-bit target
is verified on AIX 7.2: the runtime suite (tests/runtime) passes on the QEMU
VM, and zlib, Lua 5.4 (official test suite) and SQLite pass on AIX
(tests/ports). libm (musl) and the compiler runtime (compiler-rt builtins)
are built and verified; 32-bit AIX (XCOFF32) is a planned follow-up.

Headers: musl 1.2.6 (`third_party/musl`, MIT; pristine import, with AIX
adaptations committed on top — see `tools/import-musl.sh`)
+ AIX overlay (`sysroot/include-aix`) + measured values
(`sysroot/abi/macros.facts`), assembled by `tools/mkheaders.sh`.

## aixemu: run existing AIX programs on Linux (experimental)

`aixemu/aixemu PROGRAM [ARG]...` runs an unmodified 64-bit AIX (XCOFF64)
program on Linux, using your own AIX libraries (e.g. `libc.a` copied from
your AIX system into `private/vm-ref`, see `vm/fetch-ref.sh`). It needs
`vm/build-qemu.sh` (for `qemu-ppc64`) and `tools/build-binutils-linux.sh`.
IBM's own `ls` and `ksh93` run; see `docs/PLAN.md` (Phase C) for what is
missing and `docs/abi/aixemu.md` for the interface facts it relies on.

## aixlibc: an open-source AIX libc

`libc/build.sh` builds a replacement for IBM's `libc.a(shr_64.o)` (and
`libiconv.a`) from musl plus AIX-specific code, so AIX programs can run under
aixemu with no IBM files: `AIXEMU_LIB=build/libc aixemu/aixemu PROGRAM`.
IBM's own `ls`, `ksh93` and `make` run on it too (`tests/libc/run.sh`). See
`libc/README.md` and `docs/abi/aixlibc.md`.
