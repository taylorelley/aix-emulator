# 32-bit AIX ABI — measured interface facts (M5 task 0)

The 32-bit target: `long`/pointers 4 bytes, `wchar_t` 2 bytes (`unsigned
short`, `__WCHAR_MAX__` 65535), `wint_t` 4. These are the layouts the 32-bit
open headers must encode (`sysroot/include-aix/bits/alltypes.h.in` is a
64-bit template today; its constants do NOT transfer).

## How these were measured (2026-12-09, AIX 7.2 TL4 SP2 VM)

- Layouts: `python3 tools/abicheck.py sysroot/abi/abi32/<spec> -m32 --sysroot
  private/sysroot` — the 32-bit clang target (`powerpc-ibm-aix`, XCOFF32
  magic 0x01DF) against the AIX 7.2 TL4 SP2 reference headers. The reference
  tree is the VM's `/usr/include`: 16 headers covering every spec were
  cksum+size-compared against the VM and are byte-identical.
- Machine-checkable form: `sysroot/abi/abi32/{core,alltypes,stdio-file,stat,setjmp,locale,sigvec}.spec`
  with the measured `.facts` (MISSING = the type/member does not exist at
  32-bit; same set as 64-bit: cnd_t, double_t, float_t, __isoc_va_list, mtx_t,
  register_t, regoff_t). `locale.spec`/`sigvec.spec` (M5 task 3 measurements,
  formalized in task 6): `_LC_ctype_t` 80 B / `_LC_charmap_t` 108 B,
  `struct sigvec` 12 B — the layouts `libc/src/aix/{locale,compat}.c` mirror.
- Runtime gate: `tests/aixemu/progs/k32abi.c` (+ `.imp`), built three ways
  (kit 32-bit, reference-header 32-bit, kit 64-bit), linked on the VM with
  IBM `ld` + `/usr/lib/crt0.o` + `-lc -lpthreads`, and run there. All three
  runs: `k32abi: PASS`, exit 0.

## Core types and constants (abi32/core.facts)

`off_t`/`time_t`/`pid_t`/`uid_t`/`mode_t`/`size_t`/`dev_t`/`ino_t` = 4
(`nlink_t` 2). `LONG_MAX` = 2147483647. The errno/O_*/SIG*/PATH_MAX/BUFSIZ
values are width-invariant (same as `abi/core.facts`).

### struct passwd — the 7-field contract HOLDS at 32-bit

28 bytes; every field 4 bytes (pointers and ids):

| offset | field | offset | field |
|---|---|---|---|
| 0 | `pw_name` | 16 | `pw_gecos` |
| 4 | `pw_passwd` | 20 | `pw_dir` |
| 8 | `pw_uid` | 24 | `pw_shell` |
| 12 | `pw_gid` | | |

VM runtime check: `getpwnam("root")` reads back name/uid/gid/dir/shell
correctly at these offsets (k32abi L1).

### struct group

16 bytes: `gr_name` 0, `gr_passwd` 4, `gr_gid` 8 (4), `gr_mem` 12 (pointer).
VM runtime check: `getgrnam("system")` reads back correctly.

### sigset_t — 8 bytes

Two `unsigned int`s (`losigs`, `hisigs` — 64-bit has four `unsigned long`s,
32 bytes). `alignof` 4. The open headers must not carry the 64-bit shape.

### FILE — 32 bytes, field ORDER differs from 64-bit

| offset | field | type | offset | field | type |
|---|---|---|---|---|---|
| 0 | `_ptr` | ptr | 20 | `__stdioid` | int |
| 4 | `_cnt` | int | 24 | `__newbase` | ptr |
| 8 | `_base` | ptr | 28 | `_lock` | ptr |
| 12 | `_bufendp` | ptr | | | |
| 16 | `_flag` | short | | | |
| 18 | `_file` | short | | | |

(64-bit: 88 bytes, `_ptr/_base/_bufendp/__newbase/_lock/_cnt/_file/__stdioid/
_flag/_unused/_unused1[4]` — see `abi/stdio-file.facts`.) The `_IO*` flag
values are width-invariant.

**Gotcha measured on the VM:** `_iob` is a stride-indexed array
(`stdin`/`stdout`/`stderr` = `&_iob[0..2]`). With the open headers' wrong 32-bit
FILE size (52), those macros point into the middle of the real 32-byte FILEs;
a kit-built 32-bit binary linking `-lpthreads` then SIGSEGVs in
`setvbuf(stdout, ...)`. `printf` itself is a plain libc call and is safe.
Until the open FILE size is fixed, 32-bit programs must not reference `_iob`
through the headers (k32abi avoids `setvbuf` for this reason).

### timestruc_t — 8 bytes

`tv_sec` 0 (4), `tv_nsec` 4 (4). (`struct timespec`/`timeval` also 8.)

### jmp_buf — 256 bytes at 32-bit

`jmp_buf` and `sigjmp_buf` are 64 `int` values (256 bytes, alignment 4). The
64-bit open form is 85 `long` values (680 bytes); that size does NOT transfer.

VM measurement (AIX 7.2 TL4 SP2, 2026-12-09): a 32-bit probe compiled with
`clang --target=powerpc-ibm-aix` against the reference headers, linked on the
VM with IBM `ld` and `/usr/lib/crt0.o`, printed:

```text
OBS JMP sizeof(jmp_buf)=256
OBS JMP sizeof(__MTYPE)=4
```

The reference-header reproduction is `sysroot/abi/abi32/setjmp.spec` /
`setjmp.facts` (2/2 match). The 32-bit open header uses `int jmp_buf[64]`;
musl's 64-bit `unsigned __int128 __jmp_buf[32]` form is not available on the
32-bit target.

### struct stat — 116 bytes, 32-bit size field

`st_dev` 0, `st_ino` 4, `st_mode` 8, `st_nlink` 12 (2), `st_flag` 14 (2),
`st_uid` 16, `st_gid` 20, `st_rdev` 24, **`st_size` 28 (4 — plain `off_t`)**,
`st_atim` 32 / `st_mtim` 40 / `st_ctim` 48 (8 each: 4+4), `st_blksize` 56,
`st_blocks` 60, `st_vfstype` 64, `st_vfs` 68, `st_type` 72, `st_gen` 76,
`st_reserved[9]` 80. No split size at 32-bit (64-bit has `st_ssize` +
`st_padto_ll` + 8-byte `st_size` at +164, 176 total). Large files at 32-bit
need `statx`/`fstatx` (`STX_64` 0x08, `STX_64X` 0x10 — same `struct stat`;
`st_llsize` exists only in the `_KERNEL` variant) or `_LARGE_FILES`.

## pthread objects (abi32/alltypes.facts) — the libpthreads layout words

| object | 32-bit | 64-bit | | object | 32-bit | 64-bit |
|---|---|---|---|---|---|---|
| `pthread_mutex_t` | 52 | 64 | | `pthread_barrier_t` | 32 | 40 |
| `pthread_cond_t` | 44 | 48 | | `pthread_once_t` | 112 | 72 |
| `pthread_rwlock_t` | **208** | 80 | | `pthread_spinlock_t` | 24 | 24 |
| `pthread_attr_t` | 4 | 8 | | `pthread_t` / `_key_t` | 4 | 4 |
| mutex/cond/rwlock/barrier/once attr | 4 | 8 | | | | |

All alignment 4 at 32-bit. The 64-bit sizes do NOT transfer — `pthread_once_t`
and `pthread_rwlock_t` GROW at 32-bit. VM runtime check: init/lock/unlock/
broadcast/destroy on all of them succeed against the VM's libpthreads with
objects at these sizes (k32abi L2, slabs ≥ 256 bytes). `pthread_once_t`'s
static initializer is header-defined; its 112-byte size is the fact that
matters for stack/heap allocation.

Other typedefs that differ from the 64-bit template: `mbstate_t` 4, `va_list`
4, `clockid_t` 8 — a signed `long long` (alltypes.facts measures
`((clockid_t)-1 < 0) = 1`; not a 2×uint pair), `timer_t`/`blksize_t`/`dev_t`
are int-based (not `long`-compatible) at 32-bit; `off_t` stays `long`-
compatible, `nlink_t` `short`, `sa_family_t` `unsigned char`, `wctype_t`
`unsigned int`, `clock_t` and `suseconds_t` `int`. Measured C
representations (alltypes.facts `__builtin_types_compatible_p` probes):
`time_t` and `blkcnt_t` are `int`, `ino_t` is `unsigned int`, and `tv_sec`
is `int` in `struct timespec`, `struct timeval` and `struct timestruc_t` —
4 bytes like `long`, but a different C type; `bits/alltypes.h.in` encodes
exactly these. Signedness pattern matches 64-bit (alltypes.facts probes).

## _system_TB_config element width — 64-bit (ruling 3)

`_system_TB_config` (imported from `/unix`, class UA, width-invariant data)
holds **64-bit elements, big-endian in memory** — not 32-bit words.

Evidence (k32abi W, three VM runs, all widths):

- Words 0..3 read as 32-bit: `cc455d3 dd63af6d 0 6b1913xx`.
- `(mftb + off) * Xint / Xfrac` with `Xint`/`Xfrac` from
  `_system_configuration` +116/+120 (= 125/64) against
  `clock_gettime(CLOCK_REALTIME)`: the 64-bit-pair offset matches within
  ~22–59 µs; the 32-bit-word interpretation is off by ~1.8e18 ns.
- Words 2..3 as a 64-bit pair = wall-clock **seconds** exactly
  (`time(NULL)`, to the second, all runs) — a live epoch-seconds field.
- aixemu's existing 64-bit clock setup already writes it as an i64
  (`aixemu/kernel.c` setup_clock) — consistent.

`_system_configuration` words 0..31 are width-invariant (survey k32cfg);
`rtc_type`@+96 = 2, `Xint`@+116, `Xfrac`@+120 as documented in
`docs/abi/aixlibc.md` (Clocks).

## SV3264 kernel-call runtime gate — PASSES at 32-bit (ruling 2)

A 32-bit program imports `/unix` kernel functions with the same
`syscall3264` keyword the 64-bit `libc/unix.imp` uses (k32abi.imp: kread,
kwrite, kwritev, kreadv, kopen) and round-trips real data through them on
the VM:

- `kwrite`→`kread` over a pipe: 22/22 bytes, byte-identical.
- `kwritev`→`kreadv` (two-segment iovec): 22/22 bytes, byte-identical.
- `kopen` missing path → -1/ENOENT; `kread(-1)` → -1/EBADF — identical from
  64-bit.

The 64-bit comparison run behaves identically. The runtime call gate is
width-invariant at the import/class/mechanism level the survey proved
statically (SV3264 558=558); aixemu's SV3264 dispatch needs no 32-bit
variant for the call mechanism itself (the 32-bit guest execution route is a
separate M5 question — survey area 3).

## The open-header gap (M5 task 1+ worklist)

k32abi's OBS H lines, kit 32-bit build vs measured truth:

| | open (32-bit compile) | measured | | open | measured |
|---|---|---|---|---|---|
| `sigset_t` | 16 | **8** | | `pthread_mutex_t` | 32 | **52** |
| `FILE` | 52 | **32** | | `pthread_cond_t` | 24 | **44** |
| `pthread_rwlock_t` | 40 | **208** | | `pthread_once_t` | 36 | **112** |
| `pthread_spinlock_t` | 12 | **24** | | `struct stat` | 136 | **116** |
| `pthread_barrier_t` | 20 | **32** | | `jmp_buf` | 340 | **256** |
| `wchar_t` | 2 | 2 ✓ | | `passwd`/`group` | 28/16 | 28/16 ✓ |

`bits/alltypes.h.in` needs the width-conditional `_Addr`/`__LONG_MAX`/
`wchar_t`/opaque sizes above; `bits/setjmp.h` needs a 32-bit jmp_buf
(the survey's two 32-bit-only header failures); stdio's `_iob` stride follows
the FILE fix.

The 32-bit target shipped (M5, branch `32bit`): the measured layouts above
are encoded in the width-conditional open headers, `libc.a(shr.o)` builds
from them, and aixemu runs 32-bit guests. The VM-native proof and its
outcome (including the measured `main`-argc fidelity gap that keeps IBM's
`/usr/bin/{echo,head,cat}` from working correctly under our libc on real
AIX) are in `docs/abi/aixlibc.md` § Native proof and `docs/HANDOFF.md`
TODO 6.