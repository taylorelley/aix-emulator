# aixemu — process and kernel interface facts

Facts needed to run unmodified 64-bit AIX programs, with the user's own IBM
libraries, under `aixemu` (Linux, `qemu-ppc64` user mode). Observed on AIX
7.2 TL4 SP2 (VM) by probing programs, `dbx` and disassembly of `libc.a`, for
interoperability. Only interface facts are recorded; no IBM code.

## Calling convention

AIX 64-bit linkage and Linux ppc64 ELFv1 agree on what matters for calls in
both directions: function descriptors `{entry, TOC, env}`, TOC in r2 (callers
save it at 40(r1) around cross-module calls), args r3–r10, return r3,
non-volatiles r14–r31/f14–f31, LR save at 16(r1). So kernel imports are bound
to descriptors of C functions in the loader.

## Exec context (r18) and kernel data

- r18 points to a context; on AIX it sits at the top of the stack segment.
- `ctx+272` is `errno` (the kernel export `errno`/`_errno`, 8 bytes),
  `ctx+280` is `errnop` (points to `ctx+272`), `ctx+288` points to the
  user-space loader's per-process block (libc reads it as `*(&_errno + 16)`).
- `ctx+24/+32/+40`: argc, argv, envp; `ctx+264`: envp.

## User-space loader block (`ctx+288`)

- `+8`: table of descriptor pointers for loader callbacks called by libc:
  `+0` loads a module (used by `load`/`__loadx`, e.g. locale modules),
  `+80` terminates modules (called by `exit()` via `__modfini64`, r3 = block).
- byte `+21`: block version (4); `+24`: `&crt0_data` (stored by crt0).

## r19 initialisation routine

`usl_exec_init_mods(r18, &__n_pthreads, &__mod_init, malloc hook,
&crt0_data)`; on AIX it calls `__mod_init(4)` then `__mod_init(5)` before
module initialisation.

## Millicode (absolute addresses, entered by `bla` with the caller's TOC)

`___memcmp64` 0xd200, `___strstr64` 0xd600, `___memccpy64` 0xda00,
`___strcmp64` 0xde00, `___bzero64` 0xe800 (8 bytes before `___memset64`
0xe808), `___strlen64` 0xee00, `___memmove64`/`___memcpy64` 0xf400,
`___fill64` 0xfa00, `___strcpy64` 0xfe00; `getmtime_ns` 0x11600,
`thread_cputime_fast` 0x11680; no-ops: 0x8000, 0x8780, 0x8980, 0x8a00.
Page 0 is readable on AIX and libc relies on it (e.g. `*getenv()` before the
NULL test); `time()` reads the word at 0x3608.

## Time

libc computes `(mftb + _system_TB_config[0]) * Xint / Xfrac` ns, when
`_system_configuration.rtc_type` (+96) is 2; `Xint` +116, `Xfrac` +120.

## Kernel calls (selection)

| Call | Contract |
|---|---|
| `kwrite`/`kread(fd, buf, n)` | as write/read |
| `klseek(fd, off, whence, &res)` | 0/-1, new offset stored in `*res` |
| `lseek(fd, off, whence)` | returns the offset |
| `statx(path, buf, len, cmd)`, `fstatx(fd, …)` | `STX_LINK` 1 = lstat; `STX_64X` 0x10 = stat64x layout (st_size at 40) else stat (st_size at 168, int st_ssize at 40); 176 bytes |
| `getdirent(fd, buf, n)` | records `{u64 d_offset, u64 d_ino, u16 d_reclen, u16 d_namlen, d_name}` (8-aligned) |
| `kioctl(fd, 0x5800, …)` | `TXISATTY`: 0 if a terminal (isatty) |
| `getuidx(which)` | `ID_EFFECTIVE` 1, `ID_REAL` 2 |
| `kopen(path, oflag, mode)` | AIX `O_*` values (macros.facts); `AT_FDCWD` is -2 |
| `__libc_sbrk(incr)` | as sbrk (malloc) |
| `kfork()` | fork |
| `kwaitpid(int *status, pid, options, rusage, …)` | `WNOHANG` 1, `WUNTRACED` 2; status encoding as Linux, signal numbers AIX |
| `_sigaction(sig, act, oact)` | `struct sigaction` 48 bytes: handler @0, `sa_mask` @8 (32 bytes), `int sa_flags` @40 |
| `sigprocmask(how, set, oset)` | 64-bit sigset: signal *s* is bit *s*−1 of word 0 |
| `incinterval(id, value, ovalue)` | `itimerstruc_t` {interval @0, value @16}, each {i64 s, i32 ns}; at 32-bit {interval @0, value @8}, each `timestruc_t` {i32 s, i32 ns} (abi32.md) |
| `setuidx/setgidx(which, id)` | `ID_EFFECTIVE` 1, `ID_REAL` 2, `ID_SAVED` 4 |
| `socketpair`, `shutdown` | as Linux (ksh93 builds pipes from socket pairs) |

`siginfo_t` (64 bytes): `si_signo` 0, `si_errno` 4, `si_code` 8, `si_pid` 12,
`si_uid` 16, `si_status` 20. AIX signal numbers: sysroot/abi/macros.facts.

## 32-bit guests (M5, branch `32bit`)

 aixemu runs 32-bit XCOFF guests (magic `0x01DF`) on a **separate binary
pair** (ruling 1): `qemu-ppc` (the qemu fork's `ppc-linux-user` target)
running `aixemu32-loader` (the same 8 loader sources compiled
`--target=powerpc-linux-gnu`, `-m elf32ppclinux -static`, text segment
`0x100000`). The 64-bit loader execs `aixemu32` for a `0x01DF` guest (and
vice versa) with the same `--lib`/program/args; a guest matching the
loader's width runs in-process. Guest base `-B 0x10000000` (page-0 mmap
fails without it, as at 64-bit). The 32-bit loader is built with the
`-mcpu=604` baseline (a future clang default could emit isel; the loader
must not).

### Codegen baseline: `-mcpu=604` (pre-isel Book-A)

clang's default `powerpc-ibm-aix` (32-bit) emits `isel`-family instructions
(ISA 2.06+) for branchless selects; qemu-ppc's 32-bit CPU models are
`604/740/750` (Book-A, all **pre-isel**) plus the Book-E embedded families —
no model executes both isel and Book-A. The 32-bit libc, the kit's 32-bit
crt0 and every `aix-cc -maix32` guest build therefore carry `-mcpu=604`
(`libc/build.sh`, `kit/share/powerpc-ibm-aix.cfg`, read by `tools/mkkit.sh`
so crt0 and guests cannot drift). Measured: with `-mcpu=604` the assembly
isel count is zero (locale.c 18→0, iconv.c 27→0, isalnum.c 4→0) and the
fault bytes `0x7e99d01e`/`0x7cc5201e` are gone from shr.o's `.text`; an
isel probe SIGILLs (rc 132) on `-cpu 604` while the `-mcpu=604` build runs.
`-cpu e500mc` is **not** viable (Book-E lacks Book-A instructions; real
programs SIGILL). The VM (qemu-system-ppc64, POWER9-class) implements isel,
so the `-mcpu=604` libc runs natively there too (backward compatible).

### 32-bit XCOFF parse deltas (measured, M5 task 4)

Magic `0x01DF`; 40-byte Scnhdr; 32-byte loader header (`symoff` = 32);
24-byte symbol entries with 8-char inline names (copy-out when the 8th
character is non-null — the case shr.o's 398 loader csect names hit) or a
string-table offset; 12-byte relocs; the reloc set includes `R_TOC`/`R_REF`/
`R_RBR_26` — but real 32-bit loader relocations are **entirely R_POS**
(shr.o 16439/16439; linked executables 2/2): `R_TOC`/`R_RBR_26` are
link-time *section* relocs GNU ld resolves and never reach the loader, so
`relocate()` applies R_POS/R_RL/R_RLA/R_NEG (+ R_REF as a no-op) and `die`s
on the rest (the precise signal). 32-bit entry: 32 bytes.

### Width-specific facts (measured, M5 task 5)

- **Kernel-import descriptors are host words.** `sdesc[MAXK][3]` and
  `struct stubinfo` were `u64`; a 32-bit guest reads a descriptor's first
  field as a 4-byte word and on big-endian read the **high (zero) half** of
  the u64 as `fn` — every kernel call branched to address 0. Fixed to
  `unsigned long` (8 bytes at 64-bit — identical to `u64` there; 4 at
  32-bit). `aixemu_kcall`'s index is `long`.
- **`put_jump`** at 32-bit is a plain 4-instruction trampoline
  (`lis/ori/mtctr/bctr`) to a plain code address, not an ELFv1 descriptor
  deref. The millicode address table is width-selected (32-bit: memcmp
  0xd000, strstr 0xd400, memccpy 0xd800, strcmp 0xdc00, bzero 0xe000,
  memset 0xe008, strlen 0xe600, memmove 0xf000, strcpy 0xfc00).
- **`struct sigaction`** is width-specific: 64-bit 48 bytes {handler @0 (8),
  `sa_mask` @8 (32), `sa_flags` @40}; 32-bit 16 bytes {handler @0 (4),
  `sa_mask` @4 (8), `sa_flags` @12} (AIX `sys/signal.h` `struct sigaction32`).
- **The kernel-call `sa_mask` offset is width-specific** (qemu's
  `target_sigaction` = `{_sa_handler, sa_flags, sa_restorer, sa_mask}`;
  ppc defines `TARGET_SA_RESTORER`): ppc64 (abi_ulong=u64) the struct is
  56 bytes and `sa_mask` sits at **+24** (32-byte mask); ppc32
  (abi_ulong=u32) the struct is 20 bytes and `sa_mask` sits at **+12**
  (8-byte mask). `do_sigaction` reads `k->sa_mask` at that offset.
  (M5 task 5 review found a regression here — a uniform +24 was 64-bit-only;
  the fix is width-specific, source-derived and re-reviewed against the
  fork's `target_signal.h`/`syscall_defs.h`.)
- **sigsets**: AIX 32-bit `sigset_t` is 8 bytes {`unsigned losigs, hisigs`}
  (signal *s* at bit `(s-1)%32` of word `(s-1)/32`); the kernel-side set is
  8 bytes at **both** widths (qemu's `target_sigset_t` = `TARGET_NSIG/
  TARGET_ABI_BITS` words: one 64-bit word on ppc64, two 32-bit words on
  ppc32), and `rt_sigaction`/`rt_sigprocmask`/`rt_sigpending`/
  `rt_sigsuspend` reject any `sigsetsize` other than `sizeof(target_sigset_t)`.
  `sigsetsize` stays 8; the sets are carried as width-selected words
  (`KSET_WORDS`/`setword`).
- **`struct stat`**: AIX 32-bit is 116 bytes with a 4-byte `st_size` at +28
  (`abi32/stat.facts`); `STX_64X` (0x10) still selects the 64-bit `stat64x`
  layout (176 bytes), which is what the 32-bit libc's `stat64x()` asks for.
  qemu-ppc's ppc32 linux-user writes its **packed `target_stat64`** (104
  bytes) for `fstatat64`/`fstat64` — `struct lstat64` is width-selected and
  `k_fstatx` uses `fstat64` (197) at 32-bit (ppc32's `fstat` (108) writes a
  different, shorter struct).
- **`struct dirent`**: 12-byte header at 32-bit {`unsigned long d_offset`,
  `ino_t d_ino`, `unsigned short d_reclen`, `unsigned short d_namlen`,
  `char d_name[]`} (20 at 64-bit); musl's `readdir` advances by `d_reclen`.
- **`pread64`/`pwrite64`**: a 64-bit syscall argument occupies a **register
  pair** on ppc32 — qemu-ppc reads the high word from r7 and the low from
  r8, leaving r6 unused (`regpairs_aligned()` true for PPC32). Passing the
  offset in r6 alone made every 32-bit read start at offset 0.
- **`newfstatat` (291)** is `fstatat64` on ppc32 with the same argument
  shape as ppc64's `newfstatat`; qemu writes 104 bytes into the loader's
  128-byte probe buffer, so the AIX root overlay (`xpath()`) works.
- **Fault handlers** (`on_fault`/`install_fault_handlers`) are 64-bit-only
  (the Linux ppc ucontext/sigaction layouts differ and are unmeasured; they
  are debugging aids).
- **`aixemu_clone` is a deferred stub at 32-bit** (returns -1): the 32-bit
  AIX tstate/register-context layout is unmeasured (no 32-bit libpthreads
  in the kit); the gate programs are single-threaded. A 32-bit pthreads
  gate must measure the layout first.
- **`_system_configuration`/`_system_TB_config` read back as zeros** under
  the 32-bit loader's kernel emulation (the `k32cfg` probe runs to exit 0;
  a kernel-emulation fidelity item, not an execution gap).

### 32-bit execution status (M5)

Under `qemu-ppc -cpu 604/740/750` via the width-dispatched `aixemu32`:
hello + the k32 probes (k32sys/k32cfg/k32kcall/k32kload/k32sig/k32sa/
k32stk/k32mipres/k32sj/k32sjrt/k32str/k32strdf/k32priv/k32fs +
root-overlay) + the kit-built 32-bit echo/head/cat equivalents all run
to exit 0 (`tests/aixemu/progs/exec32.sh`, 19 checks). **IBM's own
`/usr/bin/{echo,head,cat}` (32-bit XCOFF) do NOT run under aixemu32**:
SIGSEGV (signal 11, rc 139) shortly after the guest's
first kernel call, before any output — not SIGILL, and `objdump -d` shows
no isel. The fault is inside IBM's stdio/buffer path (`bge` looping a
`stb` through a pointer loaded from `32(r28)`): a **libc/ABI-fidelity
difference** between IBM's binaries and the open 32-bit libc, not an
emulator execution gap. See `docs/abi/aixlibc.md` § 32-bit for the native
path (the same binaries' behaviour on real AIX under our shr.o) and the
measured root cause.
