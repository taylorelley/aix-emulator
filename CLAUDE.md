# CLAUDE.md

A clean-room, open-source toolset that is compatible with AIX:

- a cross toolchain and open sysroot that build AIX XCOFF programs on Linux;
- `aixemu`, which runs 64-bit AIX programs on Linux under qemu-ppc64;
- `aixlibc`, an open replacement for IBM's `libc.a(shr_64.o)`.

Current state and the prioritised TODO are in `docs/HANDOFF.md`. Phase
history is in `docs/PLAN.md`.

## Clean-room rules (non-negotiable)

- **No IBM material in this repo.** That covers ISOs, `.bff` files, IBM
  libraries, binaries, headers, header excerpts, disassembly and decompiled
  code. `.gitignore` excludes `*.iso`, `private/` and `build/`. Never force-add
  any of them.
- **Only interface facts may be committed:** symbol names, constants, struct
  sizes and offsets, and behaviour observed on AIX. Follow
  `docs/PROVENANCE.md`.
  - Record each fact in `docs/abi/*.md` together with its machine-checkable
    form (`sysroot/abi/*.spec` with `.facts`, or `libc/abi/`).
- **Learn behaviour as a black box**, never by reading IBM code:
  - measure layouts with `tools/abicheck.py --sysroot private/sysroot`;
  - list exports with `tools/xcoffdump.py`;
  - write small probe programs and run them on the AIX VM
    (`vm/remote.sh`, kept in `tests/aixemu/progs/`).
- **Mark contracts not yet confirmed on AIX as *(assumed)*** in the docs.
- **Where the IBM reference lives:** `private/` is a separate private repo
  (`taylorelley/aix-emulator-private`). Commit reference material there, not
  here.
  - `private/vm/` (the VM disk images and SSH key) is never pushed to either
    repo.
- **Do not edit or push `build/qemu-aix`.** It is the pinned QEMU fork from
  `vm/build-qemu.sh`.
- **Do not send the owner's personal details to external services.** Git
  commits use a repo-local identity passed with
  `git -c user.name=... -c user.email=...`. Ask the owner for these values if
  you don't have them.

## Layout

| Path | What |
|---|---|
| `sysroot/` | open AIX headers (`include-aix/`), ABI specs and facts (`abi/`), export lists (`libs/`) |
| `tools/` | toolchain and sysroot builders, ABI checkers (`abicheck.py`, `structfacts.py`, `initcheck.py`), XCOFF utilities |
| `kit/` | relocatable clang-based toolchain kit (`tools/mkkit.sh` → `build/aixkit`) |
| `aixemu/` | AIX program loader and kernel emulation for Linux |
| `aixemu/xcoff.c` | XCOFF loader |
| `aixemu/kernel.c` | `/unix` imports, `aixemu_kcall`, errno |
| `aixemu/fs.c`, `proc.c`, `ext.c` | kernel calls (`ext.c` includes kernel threads over Linux clone) |
| `aixemu/start.S` | kernel-call stubs and clone trampoline |
| `libc/` | aixlibc: musl 1.2.6 plus AIX glue (see `libc/README.md`) |
| `libc/src/aix/` | original AIX glue: syscall dispatcher, stdio façade, locale data, setjmp, compat, start |
| `libc/src/<dir>/<file>.c` | overrides musl's file of the same path |
| `libc/patch-stage.py` | scripted edits to the staged musl sources |
| `libc/unix.imp` | the kernel names libc imports from `/unix` |
| `tests/aixemu`, `tests/libc`, `tests/runtime`, `tests/linktest`, `tests/ports` | suites |
| `vm/` | scripts for the AIX 7.2 VM (QEMU) |
| `docs/abi/` | the facts every component relies on |
| `third_party/` | licences of imported code (musl MIT) |
| `build/` | build output and fetched sources (git-ignored) |
| `private/` | IBM reference material (git-ignored; separate private repo) |

## Build and test

For first-time setup on a machine, follow `docs/HANDOFF.md`. Day to day:

```sh
aixemu/build.sh                 # -> aixemu/aixemu
libc/build.sh                   # -> build/libc/{libc.a,libiconv.a,missing}
libc/build.sh --probe           # compile only (fast error check)
tools/check.sh                  # offline ABI and runtime-build checks
tests/aixemu/run.sh             # 7 PASS expected (IBM libs from private/)
tests/libc/run.sh               # 13 PASS expected (open libc; IBM ls/ksh93/make when private/ present)
AIXEMU_LIB=build/libc aixemu/aixemu PROGRAM [ARGS]
export PATH=$PWD/build/aixkit/bin:$PATH   # aix-clang etc. for building AIX programs
```

Run the relevant suites before committing. Commit at working checkpoints and
leave every suite passing.

## Things that bite

- **musl's generic Linux `bits/` headers** must come after the AIX headers,
  so they go in with `-idirafter`, never `-I`.
- **Re-exported kernel functions** need the `syscall3264` keyword in
  `unix.imp` (storage class SV3264). Without it they come out as class UA,
  and loaders treat them as data, so calls jump to address 0.
- **Millicode** (`___memmove64` etc.) is imported from a module-less `#!`
  section at fixed addresses and re-exported.
  - Calls from inside libc go to private copies, renamed by objcopy in
    `build.sh`.
  - Link with `-blibpath:/usr/lib:/lib`.
- **FILE-taking musl functions** are renamed `__m_*` (`stdio.list.h`,
  generated `rename.h`). AIX's 88-byte `FILE`/`_iob` is a façade over musl
  streams.
- **AIX numbering differs** from Linux and musl: locale categories and masks,
  `nl_langinfo` items, `RLIMIT_*`, `MAP_*`, `POLL*`, and the signal and errno
  values. The values are in `docs/abi/`.
- **The kernel exports `_thread_self`**, not `thread_self`.
  `thread_tsleep`/`thread_twakeup` have no established contract, so don't use
  them.
- **Weak data aliases** crash clang's XCOFF writer; use externs.
- **Sort and comm with `LC_ALL=C`** in scripts.
- **Under `LIBPATH` on the VM**, 32-bit IBM tools break: there is no 32-bit
  aixlibc yet.

## Style

- **C:** keep it small and plain, in the existing style.
- **Comments:** a comment says *why*, or cites the fact doc it depends on.
- **Commits:** subjects look like `component: what changed`, for example
  `aixlibc: ...`, `aixemu: ...` or `docs: ...`.
- **Docs:** when you learn a new fact, update `docs/abi/*.md` and the matching
  `.spec`/`.facts` in the same commit.
