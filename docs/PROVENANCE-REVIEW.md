# Provenance review record

Skeleton for the licence/provenance review of every committed facts file.
The rules are in [`PROVENANCE.md`](PROVENANCE.md); this file is the record of
applying them. The full review is M7-b Task 3 — this skeleton gives it its
structure; rows are filled in as each file is reviewed.

## How to review a file

1. Read the file's header comment (if any): does it name its **source** —
   not just the tool that measured it? `PROVENANCE.md` asks each fact file to
   record which of the three preferred sources it came from:
   1. IBM public documentation (Technical Reference, Files Reference, XCOFF spec)
   2. Permissively licensed open-source projects that already encode AIX facts
      (Go `golang.org/x/sys/unix` BSD-3, Rust `libc` MIT/Apache-2.0)
   3. The private reference, to check or fill gaps from 1 and 2
2. Classify the file's content: interface facts (permitted) vs header text /
   comments / code / binaries copied from IBM files (never permitted).
3. Record the result in the table below: source class (1/2/3), source detail,
   reviewer, date. If the file lacks a source statement, add one to the file
   (one line, naming the source) as part of the review.
4. Log the pass in the review log below.

Starting point: the M7 assessment
(`.superagent/sdd/2026-12-10-phase24-completion/assessment.md` § B3, on
`libpthreads` @ `b05eb54`) lists which files already name their source
(`core.facts`, `macros.facts`, `pthread-init.facts`, `docs/abi/*.md`, the
`sysroot/libs/*/*.exports` lists, `libc/pthread/implemented.exports`,
`libc/unix.imp`) and which name only the tool, not the source (`alltypes`,
`core.spec`, `extctx`, `fenv`, `ldr`, `localedef`, `pthread-init.spec`,
`sigcontext`, `stat`, `stdio-file`, `typedefs`, the four `libc/abi/*` files,
`libc/private.exports`). Re-check on the merged tree — branches have moved.

## Review log

| Date | Reviewer | Scope | Outcome |
|---|---|---|---|
| | | | |

## Per-file attribution

Status: `pending` = not yet reviewed; `ok` = source named and classified;
`fixed` = source statement added during review; `concern` = needs a ruling.

### sysroot/abi/

| File | Source class | Source detail | Reviewer | Date | Status |
|---|---|---|---|---|---|
| `alltypes.facts` | | | | | pending |
| `alltypes.spec` | | | | | pending |
| `core.facts` | | | | | pending |
| `core.spec` | | | | | pending |
| `extctx.facts` | | | | | pending |
| `extctx.spec` | | | | | pending |
| `fenv.facts` | | | | | pending |
| `fenv.spec` | | | | | pending |
| `ldr.facts` | | | | | pending |
| `ldr.spec` | | | | | pending |
| `localedef.facts` | | | | | pending |
| `localedef.spec` | | | | | pending |
| `macros.facts` | | | | | pending |
| `pthread-init.facts` | | | | | pending |
| `pthread-init.spec` | | | | | pending |
| `sigcontext.facts` | | | | | pending |
| `sigcontext.spec` | | | | | pending |
| `stat.facts` | | | | | pending |
| `stat.spec` | | | | | pending |
| `stdio-file.facts` | | | | | pending |
| `stdio-file.spec` | | | | | pending |
| `typedefs.facts` | | | | | pending |
| `typedefs.spec` | | | | | pending |

### libc/abi/

| File | Source class | Source detail | Reviewer | Date | Status |
|---|---|---|---|---|---|
| `aixlibc.facts` | | | | | pending |
| `aixlibc.spec` | | | | | pending |
| `pthread_objects.facts` | | | | | pending |
| `pthread_objects.spec` | | | | | pending |

### Export / import lists

| File | Source class | Source detail | Reviewer | Date | Status |
|---|---|---|---|---|---|
| `libc/private.exports` | | | | | pending |
| `libc/pthread/implemented.exports` | | | | | pending |
| `libc/unix.imp` | | | | | pending |
| `sysroot/libs/libbsd.a/shr_64.o.exports` | | | | | pending |
| `sysroot/libs/libc.a/aio_64.o.exports` | | | | | pending |
| `sysroot/libs/libc.a/cthread_64.o.exports` | | | | | pending |
| `sysroot/libs/libc.a/dl_64.o.exports` | | | | | pending |
| `sysroot/libs/libc.a/posix_aio_64.o.exports` | | | | | pending |
| `sysroot/libs/libc.a/pse_64.o.exports` | | | | | pending |
| `sysroot/libs/libc.a/pty_64.o.exports` | | | | | pending |
| `sysroot/libs/libc.a/shr_64.o.exports` | | | | | pending |
| `sysroot/libs/libc.a/uchar_64.o.exports` | | | | | pending |
| `sysroot/libs/libiconv.a/shr4_64.o.exports` | | | | | pending |
| `sysroot/libs/libpthreads.a/shr_xpg5_64.o.exports` | | | | | pending |

### docs/abi/ (facts documentation)

| File | Source class | Source detail | Reviewer | Date | Status |
|---|---|---|---|---|---|
| `docs/abi/aixemu.md` | | | | | pending |
| `docs/abi/aixlibc.md` | | | | | pending |
| `docs/abi/crt0-64.md` | | | | | pending |