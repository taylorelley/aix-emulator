# Wine for AIX — research decision (M6)

Date: 2026-12-10. Status: decision recorded; research milestone complete
(no build work follows from it).

**Decision: "Wine for AIX" is not feasible as a build milestone.** No prior
art was found for Wine on AIX or PowerPC-AIX, and every feasibility route is
hard-blocked on something that does not exist. This document records the
research outcome so the question is settled, not left open. The underlying
research is a sourced librarian pass (2026-12-09) covering Wine 11.23 and the
8.0/9.0/10.0/11.0 release notes, AIX 7.1/7.2 documentation with 6.1/4.3
technical references, and the WABI record 1993-1997; its sources are listed at
the end.

The research was not valueless: it confirmed that the AIX `/unix` kernel-call
surface is largely adequate for a Wine-like layer, and the two real gaps it
identified — `dlopen` of host objects, and signal delivery with real fault
context — are addressed by this project's M2 (loader; PR #4) and M4 (signal
delivery; PR #6) milestones. Both PRs are still open: until they merge, this
tree still has the `dlopen`/`dlsym` stubs (`libc/src/aix/compat.c`) and
aixemu passes AIX handlers a zeroed context (`aixemu/proc.c`).

## The question

PLAN.md Phase 5 (optional): *"Wine for AIX" research using the `/unix` import
boundary*. Concretely: is there a feasible route to running Windows programs
in an AIX context — natively on real AIX, or as guest programs under `aixemu`
— and if not, what exactly blocks it?

## What Wine needs from a host

Wine ("Wine Is Not an Emulator") reimplements the Windows API in user space.
It does not emulate a CPU and does not run Windows kernel code; a daemon
(`wineserver`) provides the kernel-like services, integrates with X11, and
converts Unix signals into native Windows exceptions.

Host-facing requirements, documented by Wine's own architecture and by its
ports to genuinely odd hosts (the PS4's FreeBSD-derived kernel, GNU/Hurd,
Haiku, Android, OpenBSD):

- processes (`fork`/`exec`, or a spawn broker);
- threads with a per-thread data base (the TEB), which needs a settable TLS
  base register — a recurring porting pain point (Haiku's `%gs`-vs-`%fs`
  difference; the OpenBSD port software-emulates the `%gs` prefix because
  userland cannot set the base);
- signals with context, converted into Windows exceptions;
- `mmap`-style address-space control with specific placements: fixed mappings
  (e.g. `KUSER_SHARED_DATA` at `0x7ffe0000`), the WoW64 low-4-GB guest space,
  W^X page flipping, and a recommended 4-KB host page size;
- `dlopen`/`dlsym` of host shared libraries: Wine's "unixlib" mechanism pairs
  each PE DLL with a host shared object reached through a `dlopen`ed function
  table (PE conversion completed in Wine 8.0, 2023);
- standard socket layouts (for `wineserver`).

Object format: Wine's PE loader is host-format independent, but Wine's *host
side* (unixlibs, loader, wineserver) is built as the host's native object
format — ELF on Linux/FreeBSD/Solaris/Haiku, Mach-O on macOS. No source
describes Wine supporting any host format beyond ELF/Mach-O; AIX's XCOFF would
be uncharted territory. Wine's supported host list (Dec 2026): Linux, FreeBSD,
ReactOS, macOS, Android (experimental), Haiku (experimental).

Wine itself does not translate foreign-CPU Windows binaries. Since Wine 9-11
the mechanism is external emulator modules: WoW64 (32-bit on 64-bit, reworked
in 9.0, fully supported in 11.0), ARM64EC (Wine 10.0), and an emulator-DLL
interface (Wine 11.x) under which FEX/Box64-style emulators plug in while Wine
handles the APIs natively. Hangover (2016-) is the precedent for running x86
Windows apps under that pattern.

## Historical precedents

**WABI — the AIX-native answer (1993-1997).** WABI ("Windows Application
Binary Interface", later "Wabi" for trademark reasons) was a Win16
compatibility layer: developed by Praxsys Technologies (1990, with Interactive
Systems Corp), Sun acquired the assets in 1992, and IBM obtained the right to
offer it on RS/6000 workstations in 1993 — "Wabi 1.1 for AIX" is a documented
AIX product (IBM and HP charged $249/$395 in 1994). It ran Windows
3.x/3.11/For-Workgroups applications by re-implementing `user.dll`,
`kernel.dll` and `gdi.dll` and interpreting/translating x86 instructions
(block-translation on RISC hosts) — without emulating PC hardware and without
running DOS applications. The best public engineering record is Sun's Hot
Chips VIII talk "Wabi Cpu Emulation" (1996). Development was discontinued in
December 1997; the final Sun version was Wabi 2.2 rev E (Solaris 2.6 only).
It answers "Windows 3.x on AIX" — proprietary, dead, and pre-Win32.

**Wine on PowerPC Linux — the closest modern analogue.** Real, sourced
activity exists on PPC64LE *Linux*: Raptor Engineering contributed PowerPC64LE
Winelib support (2019); Andre Hentschel's 22-patch port of Wine to PPC64
(POWER9, partly for Hangover) landed in Wine git ahead of Wine 6.2
(2020-2021); Hangover ran x86 Windows apps on PPC64LE via QEMU-based emulator
DLLs (2020, "highly experimental") but dropped PPC64le after its 0.8.x
releases (QEMU integration removed entirely in 10.11, 2025; FEX/Box64 remain).
Wine 5.11 (June 2020) removed the obsolete 32-bit PowerPC host architecture.
Note the endianness: the upstream PPC64 work is little-endian Linux (ppc64le).

**Wine on AIX — nothing found.** No Wine port, no wine-devel/wine-historic
discussion of AIX as a target, and no academic writing on Wine on AIX or
PowerPC-AIX was found (searched: the wine-devel archive index at marc.info,
web search, Wine wiki material). This is absence of evidence, not proof of
absence — AIX porting communities do form (e.g. the OpenJDK PowerPC/AIX port
project), but none has produced Wine. For context, early Wine (1994, Linux and
NetBSD only) was explicitly modeled on Wabi.

## The `/unix` boundary mapping

AIX programs reach the kernel by importing symbols from the `/unix` name
space: exported symbols marked `syscall32`, `syscall64` or `syscall3264`
become system calls (public IBM kernel-extension documentation). This is
exactly the surface this project models — `libc/unix.imp` (669 imported kernel
symbols) and the aixemu handler tables. At the ABI level libc does not know
syscall numbers up front; it imports kernel symbols and calls them through
TOC-resolved function descriptors (community reverse-engineering writeups;
interface facts only). Mapping Wine's host requirements onto that surface:

| Wine needs | AIX `/unix` surface | State in this stack |
|---|---|---|
| Memory mapping | `mmap`/`munmap`/`mprotect`/`madvise` | present; `mmap`/`munmap`/`mprotect` forward to the host in aixemu, `madvise` is a no-op stub |
| Process creation | `kfork`, `execve` | present; implemented (WinePS4 shows the spawn-broker cost when absent) |
| Threads | `thread_create`/`thread_setstate` | present; aixlibc's libpthreads builds on them |
| Signals with context | `sigaction`, `sigaltstack`, `sigwaitinfo`/`sigqueue` | present at call level; **real fault-context delivery is the gap, addressed by M4 (PR #6, pending merge); this tree passes a zeroed context** |
| Dynamic loading of host objects | `dlopen`/`dlsym` (and `kload`/`kloadquery`) | **is the gap, addressed by M2 (mini-loader; PR #4, pending merge); this tree still has the stubs** |
| IPC / synchronization | `socketpair`, `kill`, SysV `shm*` | `socketpair` implemented; `shm*` coverage not exhaustively checked |
| Host object format | XCOFF user objects | the boundary is names + calling conventions, not format; Wine's host side has never been built for anything but ELF/Mach-O |

The AIX documentation describes two signal-model rules for threaded programs.
Signal handlers are maintained at **process** level (any thread can change
them; IBM strongly recommends `sigwait` over `sigaction` in multithreaded
code). That alone is not a conflict: Linux dispositions are process-wide too,
and Wine copes because a synchronous fault is delivered to the thread that
caused it. That AIX also delivers a synchronous fault to the faulting thread
is *(assumed)*, not VM-checked. The specific concern is the second rule:
**no pthread routines may be called from a signal handler** (deadlock risk)
*(assumed: documented, not VM-checked)*. Wine's fault handlers run real work
on the faulting thread (building the exception record and context, and
dispatching to Windows handlers that may take locks), so a strict reading
of that rule conflicts with Wine's signal-to-exception model as it works on
Linux.

The research's conclusion on the boundary: it maps onto Wine's requirements
*mostly* cleanly. The two real gaps — `dlopen` of host objects, and signal
delivery with real fault context — are addressed by this project's M2 (the
aixlibc mini-loader: one implementation running on both real AIX and aixemu,
VM-verified against the public loader contracts; PR #4) and M4 (real ucontext
fill from the fault frame, AIX `si_code`/`siginfo`, default death by signal;
PR #6). Both PRs are pending merge, so this tree does not have those fixes
yet. What remains are not kernel-call boundaries at all (next section).

## Feasibility routes — all hard-blocked

**Route A: Wine ported natively to AIX** (real AIX, or as an `aixemu` guest).
Precedent: Wine has upstream PPC64 code (ppc64le Linux, from Wine 6.2) and has
been ported to genuinely odd hosts. Blockers, all factual: (1) Wine's Unix
side must be built for AIX/XCOFF — no precedent anywhere; (2) the AIX
rule against pthread routines in signal handlers vs Wine's signal-based
exceptions; (3) TLS/TEB base-register support for PE code;
(4) address-space control (fixed mappings, low-4G, W^X, page size) —
unverified on AIX; (5) the XCOFF host-format question. On real AIX this is a
multi-year research port with no prior art; as an aixemu guest the kernel
surface is ours to extend, which removes some blockers but not the
XCOFF/toolchain one. Verdict: possible in principle, unproven, largest effort.

**Route B: Wine under an x86 emulator on AIX** (the Hangover pattern). The
Wine side is ready-made (the emulator-module interface since Wine 11). Hard
blocker: every candidate emulator (QEMU user-mode, FEX, Box64) targets
Linux/macOS/Windows *hosts*; no AIX host port of any of them exists. QEMU's
AIX involvement is strictly guest-side (PReP/40p and pseries system
emulation; Nutanix runs AIX VMs on QEMU — again guest-side). Porting an
x86-to-PPC64 user-mode emulator to AIX is itself a large project. Verdict:
architecturally clean, blocked on a nonexistent host-side emulator port.

**Route C: DOSBox-style DOS/Windows-3.x emulation.** No evidence DOSBox has
ever been ported to AIX/PowerPC (searched; nothing found). Wine itself
delegates MS-DOS programs to an external DOSBox. Historically the
Unix-workstation answer to DOS was full PC-hardware emulation (SunPC/SoftPC,
Merge/Locus), which WABI deliberately did not do. Verdict: no AIX precedent;
a new DOSBox port (x86 + SDL) to AIX — the same host-emulation problem as
Route B minus the Windows API layer.

**Route D: WABI** — the historical answer, not a route: Win16-only,
proprietary, dead since December 1997. Its engineering record (Hot Chips VIII)
remains the best public document on doing x86-Windows-on-RISC-Unix without
full PC emulation.

**For aixemu specifically**, the only cheap "Windows apps" story is not
Wine-on-AIX at all: it is Wine running on the *Linux host* outside the
emulation — trivially available, but that is Wine-on-Linux, sees no AIX state,
and is not what the question asked. Anything that makes Windows programs *AIX
citizens* (guest programs under aixemu, or native on real AIX) runs into the
remaining blockers first.

## Decision

**Wine-for-AIX is recorded as a completed research outcome, not a build
milestone.** Rationale:

1. No prior art was found for Wine on AIX in any searched source (absence of
   evidence, stated as such).
2. The remaining blockers — the AIX rule against pthread routines in signal
   handlers vs Wine's per-thread exception model, the unverified
   address-space assumptions (fixed low-4G mappings, W^X, page size), and the XCOFF-vs-ELF host-format
   question — exceed what an AIX host provides without a major porting effort.
3. Every route is hard-blocked on something that does not exist: a native
   Wine build for XCOFF; an AIX-host x86 emulator; a DOSBox port.

The question is settled and should not be re-opened as a build task. The
routes and blockers are recorded here so that a future change of heart starts
from facts, not from a blank page.

## What the research confirmed and informed

- The AIX `/unix` kernel-call surface is largely adequate for a Wine-like
  layer: memory, processes, threads, signals, sockets and dynamic loading all
  exist at the documented kernel-call level.
- The two real gaps the boundary analysis identified — `dlopen` of host
  objects, and signal delivery with real fault context — are exactly the gaps
  this project addresses in M2 (loader; PR #4) and M4 (signal delivery;
  PR #6), both pending merge. The research and those milestones converged on
  the same surface; the table above marks what this tree has today.
- Wine's port-requirement evidence (WinePS4, Hurd, Haiku, OpenBSD) is a useful
  checklist for any future exotic-host work — including for this project's own
  remaining aixemu gaps, which M4 (pending merge) partially closes.

## Open and uncertain items (honesty record)

- **"No Wine-on-AIX" is absence of evidence**, not proof: the searched indexes
  (wine-devel archive, Wine wiki, web) are not exhaustive of private or dead
  efforts.
- **Endianness**: Wine's upstream PPC64 support is ppc64 *little-endian*
  Linux; whether AIX 64-bit endianness matches was not verifiable from a
  fetched source. This project's docs record AIX 64-bit *linkage* agreeing
  with ppc64 ELFv1 for calls (`docs/abi/aixemu.md`) — that is not an
  endianness statement.
- **"No AIX host port of QEMU/FEX/Box64"** rests on documented platform lists
  plus absence of evidence — the same epistemic status as the Wine claim.
- **AIX 7.2's `sigaction` documentation** lists only `SA_ONSTACK`/
  `SA_OLDSTYLE`/`SA_NOCLDSTOP`, while this project's VM-verified records show
  `sa_sigaction` and `siginfo_t` working — the `SA_SIGINFO` delivery path was
  VM-verified in M4 (probe ksigctx, in PR #6, pending merge), and the
  64-byte `siginfo_t` layout (`si_signo`@0, `si_errno`@4, `si_code`@8,
  `si_pid`@12, `si_uid`@16, `si_status`@20) is recorded in `docs/abi/aixemu.md`. The VM-verified record
  wins; the doc discrepancy is noted, not resolved.
- **Address-space assumptions** (fixed low-4G reservations,
  KUSER_SHARED_DATA-style fixed mappings, W^X page flipping, `MAP_FIXED`
  semantics, 4-KB pages) were not verifiable from public AIX documentation in
  the research session.
- **`shm*` coverage** in aixemu was not exhaustively checked (flagged
  unverified, not asserted absent).

## Clean-room note

Per `docs/PROVENANCE.md`: this document records public interface facts,
historical record, and public documentation only — no IBM code or text. WABI
is proprietary and dead; it is cited as historical record. Wine is LGPL-2.1:
any future Wine-derived code would inherit its licence obligations.

## Sources

Key sources from the research pass (2026-12-09), by topic:

- Wine architecture: <https://wiki.winehq.org/Wine_Developer's_Guide/Architecture_Overview>;
  <https://en.wikipedia.org/wiki/Wine_(software)>;
  <https://www.winehq.org/announce/8.0>; <https://www.winehq.org/announce/11.0>;
  <https://blog.hiler.eu/wine-pe-to-unix>;
  <https://gitlab.winehq.org/wine/wine/-/wikis/Emulation>;
  <https://gitlab.winehq.org/wine/wine/-/releases/wine-11.23>
- Port-requirement evidence:
  <https://deepwiki.com/iHaiDeeZ/WinePS4/2.3-wine-porting-layer>;
  <https://www.gnu.org/software/hurd/open_issues/wine.html>;
  <https://discuss.haiku-os.org/t/my-progress-in-porting-wine/11741>;
  <https://www.linux.org/threads/wine-ported-to-openbsd.73035>;
  <https://github.com/Broyojo/hadron/blob/main/docs/architecture.md>;
  <https://github.com/metalsharp/MetalSharp-Wine/blob/main/docs/STATUS.md>
- WABI/Wabi: <https://en.wikipedia.org/wiki/Wabi_(software)>;
  <https://old.hotchips.org/wp-content/uploads/hc_archives/hc08/2_Mon/HC8.S2/HC8.2.1.pdf>;
  <https://foldoc.org/Wabi>; <https://everythinglinux.org/wabi/>;
  <https://en.wikipedia.org/wiki/Application_Programming_Interface_for_Windows>;
  <https://www.linuxjournal.com/article/2757>
- Wine on POWER / Hangover:
  <https://www.phoronix.com/news/Raptor-Improving-POWER-Wine>;
  <https://www.phoronix.com/news/Wine-For-Alt-Archs>;
  <https://www.phoronix.com/news/WINE-August-2020-POWER>;
  <https://www.phoronix.com/news/WINE-PPC64-Starts-Landing>;
  <https://github.com/AndreRH/hangover>;
  <https://www.phoronix.com/news/Hangover-Alpha-2>;
  <https://www.phoronix.com/news/Hangover-10.11-Released>;
  <https://www.codeweavers.com/blog/mjohnson/2026/7/31/crossover-preview-the-right-to-bear-arm64-on-mac>
- AIX `/unix` boundary and signals:
  <https://www.ibm.com/docs/sk/ssw_aix_71/kernelextension/kernelextension_pdf.pdf>;
  <https://www.ibm.com/docs/en/ssw_aix_72/pdf/kernelextension_pdf.pdf>;
  <http://public.dhe.ibm.com/systems/power/docs/aix/61/basetrf1_pdf.pdf>;
  <https://www.ibm.com/docs/en/aix/7.2.0?topic=programming-signal-management>;
  <https://www.ibm.com/docs/en/aix/7.2.0?topic=s-sigaction-sigvec-signal-subroutine>;
  <https://www.ibm.com/docs/en/aix/7.1.0?topic=services-s>;
  <http://ps-2.kev009.com/tl/techlib/manuals/adoclib/libs/basetrf2/sigaltst.htm>;
  <https://blog.theldus.moe/posts/the-weird-way-aix-handles-syscalls>;
  <https://blog.theldus.moe/aix-user>
- QEMU on AIX (guest-side only): <https://worthdoingbadly.com/aixqemu/>;
  <https://computernewb.com/wiki/QEMU/PowerPC>;
  <https://tyom.blogspot.com/2019/04/aixprep-under-qemu-how-to.html>
- Repo-internal facts: `libc/unix.imp` (669 imported kernel symbols);
  `docs/abi/aixemu.md` (VM-verified signal records); the M2 (PR #4) and M4
  (PR #6) milestone records.
