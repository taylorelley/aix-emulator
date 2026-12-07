# aixkit (working name)

Open-source toolset for building 64-bit AIX software on Linux, built clean-room
from public documentation, permissively licensed open-source facts, and private
study of licensed AIX 7.2 media for interoperability. See `docs/PROVENANCE.md`.

Status: links valid XCOFF64 executables whose dynamic-link interface matches
linking against IBM's libraries. **Nothing has been run on a real AIX system yet.**

## Quick start

```sh
tools/build-binutils.sh        # GNU binutils 2.47, AIX target -> build/toolchain
tools/mksysroot.sh             # open sysroot -> build/sysroot
tools/mkkit.sh                 # relocatable toolchain -> build/aixkit
export PATH=$PWD/build/aixkit/bin:$PATH
aix-cc hello.c -o hello        # 64-bit AIX executable
```

Requires clang (18+), python3, gcc/make (for binutils).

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

See `docs/PLAN.md` for current status, phases and the to-do list. Main gaps:
nothing has run on AIX yet (the test VM is being set up), libm and the
compiler runtime are placeholders, and the target is 64-bit only.

Headers: musl 1.2.6 (`third_party/musl`, MIT, unmodified) + AIX overlay
(`sysroot/include-aix`) + measured values (`sysroot/abi/macros.facts`),
assembled by `tools/mkheaders.sh`.
