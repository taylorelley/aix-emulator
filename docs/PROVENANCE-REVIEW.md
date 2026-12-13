# Provenance review record

The licence/provenance review of every committed facts file. The rules are in
[`PROVENANCE.md`](PROVENANCE.md); this file is the record of applying them.

**Scope of this pass (M7-b Task 3, 2026-12-10):** the facts files that exist
on the `phase4-packaging` branch (merge base with `libpthreads`: `b05eb54`).
**Merged-tree update (PR #15 fix round, 2026-12-14):** the milestone additions
— the M5 `sysroot/abi/abi32/` specs, the M7-a `sysroot/abi/phase2.spec`/`.facts`,
`docs/abi/abi32.md` + `docs/abi/phase2.md`, and the M3/M4/M5/M6/M7-a doc updates —
now exist on `origin/main` and will therefore be on the tree once PR #15 merges.
They are **pending re-check under this record**; this pass did not review them
and no attribution is claimed for them here. The skeleton's own note
("Re-check on the merged tree — branches have moved") stands. No attributions
are fabricated for files that cannot be seen here. Committed files on
`origin/main` whose comments say interface facts were learned by disassembly
of IBM code are additionally flagged `concern` below (checked with
`git show origin/main:<path> | grep -ni disassembl`); that check does not
clear the pending abi32/phase2 re-check.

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

Starting point (at `b05eb54`): these files already named their source:
`core.facts`, `macros.facts`, `pthread-init.facts`, the two `libc/abi/*.spec`
files, `docs/abi/*.md`, the `sysroot/libs/*/*.exports` lists,
`libc/pthread/implemented.exports` and `libc/unix.imp`. These named only the
tool, not the source: `alltypes`, `core.spec`, `extctx`, `fenv`, `ldr`,
`localedef`, `pthread-init.spec`, `sigcontext`, `stat`, `stdio-file`,
`typedefs`, the two `libc/abi/*.facts` files and `libc/private.exports`. This
pass added the missing one-line source statements (status `fixed` below).
The milestone-branch files are re-checked on the merged tree.

## Review log

| Date | Reviewer | Scope | Outcome |
|---|---|---|---|
| 2026-12-10 | M7-b implementer (Task 3) | All facts/interface files on `phase4-packaging` (merge base with `libpthreads`: `b05eb54`): 23 `sysroot/abi/*.{spec,facts}`, 4 `libc/abi/*`, 14 export/import lists, 3 `docs/abi/*.md` | All 44 files reviewed. Content classified **interface facts (permitted)** throughout — no IBM header text, code, or binaries copied; only symbol names, constant values, struct layouts, and observed contracts. 23 files lacked a source statement (named only the tool `clang`/`hdrscan`, or had no header): a one-line source statement was added to each (status `fixed`). 21 files already named their source: 19 are status `ok`; `docs/abi/aixemu.md` and `docs/abi/crt0-64.md` are status `concern` because they say they were learned partly by disassembly (see the note under the docs/abi table). `tools/check.sh` re-run after the edits: rc=0, all abi specs still match (core 47/47, stat 49/49, sigcontext 21/21, etc.); `libc/abi/aixlibc.spec` 67/67 and `pthread_objects.spec` 20/20 against `private/sysroot`. Milestone-branch additions (abi32/, phase2.spec/facts, abi32.md/phase2.md, M3–M7-a docs) **not on this branch** — deferred to the merged-tree re-check. |
| 2026-12-14 | PR #15 fix round | `origin/main` files not on `phase4-packaging` whose comments name disassembly of IBM code (`git show origin/main:<path> \| grep -ni disassembl`) | Five further files flagged `concern` for the same owner ruling (`libc/src/aix/cxxrt.c`, `libc/src/aix/ntoa.c`, `libc/src/aix/regex7.c`, `tests/aixemu/progs/m3ctors.c`, `tests/aixemu/progs/m3wave4.c`); `tests/aixemu/progs/kpth-fire.c` was already flagged above. No status changed to `ok`; the ruling is unresolved. The abi32/phase2 files now on `origin/main` remain pending re-check under this record — not reviewed here. |

## Per-file attribution

Status: `pending` = not yet reviewed; `ok` = source named and classified;
`fixed` = source statement added during review; `concern` = needs a ruling.

Content classification for every file below: **interface facts (permitted)** —
symbol names, constant values, struct sizes/offsets, observed contracts. None
contain header text, comments, code, or binaries copied from IBM files.

Reviewer for this pass: `M7-b implementer (Task 3)`, date `2026-12-10`.

### sysroot/abi/

| File | Source class | Source detail | Reviewer | Date | Status |
|---|---|---|---|---|---|
| `alltypes.facts` | 3 | AIX 7.2 TL4 SP2 headers (private reference); sizeof/alignof of musl alltypes | M7-b impl (T3) | 2026-12-10 | fixed |
| `alltypes.spec` | 3 | AIX 7.2 TL4 SP2 reference (private/sysroot); probe spec | M7-b impl (T3) | 2026-12-10 | fixed |
| `core.facts` | 3 (+2) | AIX 7.2 TL4 headers (private reference); cross-checked against Go `golang.org/x/sys/unix` (BSD-3) | M7-b impl (T3) | 2026-12-10 | ok |
| `core.spec` | 3 | AIX 7.2 TL4 SP2 reference (private/sysroot); probe spec | M7-b impl (T3) | 2026-12-10 | fixed |
| `extctx.facts` | 3 | AIX 7.2 TL4 SP2 headers (private reference); `__extctx`/`ucontext_t`/`RTLD_MEMBER` | M7-b impl (T3) | 2026-12-10 | fixed |
| `extctx.spec` | 3 | AIX 7.2 TL4 SP2 reference (private/sysroot); probe spec | M7-b impl (T3) | 2026-12-10 | fixed |
| `fenv.facts` | 3 | AIX 7.2 TL4 SP2 headers (private reference); fenv_t/FE_* | M7-b impl (T3) | 2026-12-10 | fixed |
| `fenv.spec` | 3 | AIX 7.2 TL4 SP2 reference (private/sysroot); probe spec | M7-b impl (T3) | 2026-12-10 | fixed |
| `ldr.facts` | 3 | AIX 7.2 TL4 SP2 headers (private reference); `ld_info`/L_* | M7-b impl (T3) | 2026-12-10 | fixed |
| `ldr.spec` | 3 | AIX 7.2 TL4 SP2 reference (private/sysroot); probe spec | M7-b impl (T3) | 2026-12-10 | fixed |
| `localedef.facts` | 3 | AIX 7.2 TL4 SP2 headers (private reference); `_IS*`/`_LC_ctype_t` | M7-b impl (T3) | 2026-12-10 | fixed |
| `localedef.spec` | 3 | AIX 7.2 TL4 SP2 reference (private/sysroot); probe spec | M7-b impl (T3) | 2026-12-10 | fixed |
| `macros.facts` | 3 | AIX 7.2 TL4 values, measured with `tools/hdrscan.py` (private reference); interface facts | M7-b impl (T3) | 2026-12-10 | ok |
| `pthread-init.facts` | 3 | AIX 7.2 TL4 initializer bytes (private reference); `tools/initcheck.py` | M7-b impl (T3) | 2026-12-10 | ok |
| `pthread-init.spec` | 3 | AIX 7.2 TL4 SP2 reference (private/sysroot); probe spec | M7-b impl (T3) | 2026-12-10 | fixed |
| `sigcontext.facts` | 3 | AIX 7.2 TL4 SP2 headers (private reference); sigcontext/mcontext/ucontext | M7-b impl (T3) | 2026-12-10 | fixed |
| `sigcontext.spec` | 3 | AIX 7.2 TL4 SP2 reference (private/sysroot); probe spec | M7-b impl (T3) | 2026-12-10 | fixed |
| `stat.facts` | 3 | AIX 7.2 TL4 SP2 headers (private reference); `struct stat` layout | M7-b impl (T3) | 2026-12-10 | fixed |
| `stat.spec` | 3 | AIX 7.2 TL4 SP2 reference (private/sysroot); probe spec | M7-b impl (T3) | 2026-12-10 | fixed |
| `stdio-file.facts` | 3 | AIX 7.2 TL4 SP2 headers (private reference); FILE/`_IO*`/procentry64 | M7-b impl (T3) | 2026-12-10 | fixed |
| `stdio-file.spec` | 3 | AIX 7.2 TL4 SP2 reference (private/sysroot); probe spec | M7-b impl (T3) | 2026-12-10 | fixed |
| `typedefs.facts` | 3 | AIX 7.2 TL4 SP2 headers (private reference); typedef'd struct sizes | M7-b impl (T3) | 2026-12-10 | fixed |
| `typedefs.spec` | 3 | AIX 7.2 TL4 SP2 reference (private/sysroot); probe spec | M7-b impl (T3) | 2026-12-10 | fixed |

### libc/abi/

| File | Source class | Source detail | Reviewer | Date | Status |
|---|---|---|---|---|---|
| `aixlibc.facts` | 3 | AIX 7.2 TL4 SP2 reference (private/sysroot); locale/stat64x/FP-trap layouts | M7-b impl (T3) | 2026-12-10 | fixed |
| `aixlibc.spec` | 3 | AIX 7.2 TL4 SP2 reference (private/sysroot); probe spec (names source in header) | M7-b impl (T3) | 2026-12-10 | ok |
| `pthread_objects.facts` | 3 | AIX 7.2 TL4 SP2 reference (private/sysroot); pthread object layouts | M7-b impl (T3) | 2026-12-10 | fixed |
| `pthread_objects.spec` | 3 | AIX 7.2 TL4 SP2 reference (private/sysroot); probe spec (names source in header) | M7-b impl (T3) | 2026-12-10 | ok |

### Export / import lists

| File | Source class | Source detail | Reviewer | Date | Status |
|---|---|---|---|---|---|
| `libc/private.exports` | — | Original to this project: the `__aixlibc_*` private interface between libc.a and the re-export modules. Not AIX interface facts. | M7-b impl (T3) | 2026-12-10 | fixed |
| `libc/pthread/implemented.exports` | 3 | Subset of `sysroot/libs/libpthreads.a/shr_xpg5_64.o.exports` (private reference); names only | M7-b impl (T3) | 2026-12-10 | ok |
| `libc/unix.imp` | 3 | AIX 7.2 libc.a(shr_64.o) XCOFF loader section (private reference); interface facts | M7-b impl (T3) | 2026-12-10 | ok |
| `sysroot/libs/libbsd.a/shr_64.o.exports` | 3 | AIX 7.2 TL4 SP2 XCOFF loader section (private reference); `tools/extract-exports.sh` | M7-b impl (T3) | 2026-12-10 | ok |
| `sysroot/libs/libc.a/aio_64.o.exports` | 3 | AIX 7.2 TL4 SP2 XCOFF loader section (private reference); `tools/extract-exports.sh` | M7-b impl (T3) | 2026-12-10 | ok |
| `sysroot/libs/libc.a/cthread_64.o.exports` | 3 | AIX 7.2 TL4 SP2 XCOFF loader section (private reference); `tools/extract-exports.sh` | M7-b impl (T3) | 2026-12-10 | ok |
| `sysroot/libs/libc.a/dl_64.o.exports` | 3 | AIX 7.2 TL4 SP2 XCOFF loader section (private reference); `tools/extract-exports.sh` | M7-b impl (T3) | 2026-12-10 | ok |
| `sysroot/libs/libc.a/posix_aio_64.o.exports` | 3 | AIX 7.2 TL4 SP2 XCOFF loader section (private reference); `tools/extract-exports.sh` | M7-b impl (T3) | 2026-12-10 | ok |
| `sysroot/libs/libc.a/pse_64.o.exports` | 3 | AIX 7.2 TL4 SP2 XCOFF loader section (private reference); `tools/extract-exports.sh` | M7-b impl (T3) | 2026-12-10 | ok |
| `sysroot/libs/libc.a/pty_64.o.exports` | 3 | AIX 7.2 TL4 SP2 XCOFF loader section (private reference); `tools/extract-exports.sh` | M7-b impl (T3) | 2026-12-10 | ok |
| `sysroot/libs/libc.a/shr_64.o.exports` | 3 | AIX 7.2 TL4 SP2 XCOFF loader section (private reference); `tools/extract-exports.sh` | M7-b impl (T3) | 2026-12-10 | ok |
| `sysroot/libs/libc.a/uchar_64.o.exports` | 3 | AIX 7.2 TL4 SP2 XCOFF loader section (private reference); `tools/extract-exports.sh` | M7-b impl (T3) | 2026-12-10 | ok |
| `sysroot/libs/libiconv.a/shr4_64.o.exports` | 3 | AIX 7.2 TL4 SP2 XCOFF loader section (private reference); `tools/extract-exports.sh` | M7-b impl (T3) | 2026-12-10 | ok |
| `sysroot/libs/libpthreads.a/shr_xpg5_64.o.exports` | 3 | AIX 7.2 TL4 SP2 XCOFF loader section (private reference); `tools/extract-exports.sh` | M7-b impl (T3) | 2026-12-10 | ok |

### docs/abi/ (facts documentation)

| File | Source class | Source detail | Reviewer | Date | Status |
|---|---|---|---|---|---|
| `docs/abi/aixemu.md` | 3 | Observed on AIX 7.2 TL4 SP2 (VM) by probing programs, `dbx` and, per its header, disassembly of `libc.a`; interface facts, no IBM code reproduced | M7-b impl (T3) | 2026-12-10 | concern |
| `docs/abi/aixlibc.md` | 3 | Private reference (AIX 7.2 TL4 SP2 libraries/headers) + AIX VM observations; interface facts, no IBM code | M7-b impl (T3) | 2026-12-10 | ok |
| `docs/abi/crt0-64.md` | 3 | AIX 7.2 TL4 profiling start file `gcrt0_64.o` (private reference), learned by disassembly; the `init_64.o` section from `libpthreads.a(init_64.o)` (private reference), also disassembled. Interface facts, no IBM code reproduced | M7-b impl (T3) | 2026-12-10 | concern |

**Owner ruling needed (`concern` rows above).** `CLAUDE.md` says behaviour
is learned as a black box, never by reading IBM code, but `docs/abi/crt0-64.md`
(from `gcrt0_64.o` and `libpthreads.a(init_64.o)`) and `docs/abi/aixemu.md`
(from `libc.a`) say they were learned partly by disassembly. The recorded
content is interface facts only and is left as it is. The owner should rule
whether to keep these facts or re-derive them by black-box probes on the AIX
VM (for example: entry-register and stack contents observed from a probe's
`__start`, and the `__pth_init_routine` hook observed by linking a probe
against `libpthreads.a`), then update the status.

Outside this review's scope (not facts files), the same question applies to
`tests/aixemu/progs/kpth-fire.c`, whose comment says the `init_64.o` hook
layout was "verified by disassembly" (`origin/main` line 14).

On the merged tree — i.e. the files on `origin/main` that this branch does
not yet contain — the following committed files likewise say in their header
comments that interface facts were learned from disassembly of IBM code
(verified per file with `git show origin/main:<path> | grep -ni disassembl`
on 2026-12-14). They are recorded `concern` for the same owner ruling; no
status is changed to `ok` and the ruling is not resolved here. This list is
the result of that merged-tree check for non-facts source/probe files; it
does not claim that the pending abi32/phase2 re-check (below) has been done.

| File (on `origin/main`) | Source class | Source detail | Reviewer | Date | Status |
|---|---|---|---|---|---|
| `libc/src/aix/cxxrt.c` | 3 | `origin/main` line 11: what IBM's libc does with `__run_initial_ctors`/`__run_final_dtors` "measured from the disassembly of `libc.a(shr_64.o)`"; interface facts only | PR #15 fix round | 2026-12-14 | concern |
| `libc/src/aix/ntoa.c` | 3 | `origin/main` lines 12–13: `inet_ntop6_zone` mapping "read from the disassembly of `private/vm-ref/libc.a(shr_64.o)`"; interface facts only | PR #15 fix round | 2026-12-14 | concern |
| `libc/src/aix/regex7.c` | 3 | `origin/main` line 15: IBM's `regcmp`/`regex` implementation "read from the disassembly of `private/vm-ref/libc.a(shr_64.o)`"; interface facts only | PR #15 fix round | 2026-12-14 | concern |
| `tests/aixemu/progs/m3ctors.c` | 3 | `origin/main` line 21: IBM libc's one context argument to `__run_initial_ctors` "measured from its disassembly" | PR #15 fix round | 2026-12-14 | concern |
| `tests/aixemu/progs/m3wave4.c` | 3 | `origin/main` line 15: "The IBM `inet_ntop6_zone` disassembly (vm-ref libc) fixes its mapping" | PR #15 fix round | 2026-12-14 | concern |

### Milestone additions on main (pending re-check on the merged tree)

The following files exist on `origin/main` and will be on the tree once
PR #15 merges. They are **pending re-check under this record** on the merged
tree; they were not reviewed in the 2026-12-10 pass above, and no attribution
is claimed for them here.

| File (on `origin/main`) | Branch it came from | Note |
|---|---|---|
| `sysroot/abi/abi32/*.spec`, `*.facts` | `32bit` (M5, PR #7) | 32-bit layouts; pending re-check on merged tree |
| `sysroot/abi/phase2.spec`, `phase2.facts` | `phase2-completion` (M7-a, PR #9) | Phase-2 struct layouts; pending re-check on merged tree |
| `docs/abi/abi32.md` | `32bit` (M5) | 32-bit contracts; pending re-check on merged tree |
| `docs/abi/phase2.md` | `phase2-completion` (M7-a) | Phase-2 measured layouts; pending re-check on merged tree |
| M3/M4/M5/M6/M7-a doc updates (HANDOFF/PLAN/abi notes) | respective branches | pending re-check on merged tree |