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

**A function pointer IS a function descriptor** (verified in the kit
clang's codegen and by the oracle's `dlsym(h,"greet")` = dataorg+8): an
indirect call `fn()` loads `entry=[fn]` and `TOC=[fn+8]` from the pointer's
target, switches r2 to it, and calls entry — the caller does NOT branch to
the pointer value itself. Consequences: a module's exported function symbol
is the .data descriptor address (what dlsym/import binding returns), and a
descriptor-address value is callable as a plain function pointer. The
pthread tramp's manual `mr 2` switch is harmless but dead code for
descriptor calls (the compiler's sequence overwrites r2 anyway).

## Module init/fini (`__rtinit`)

The AIX loader's module initialisation table: a data symbol `__rtinit`
whose value is the table (layout measured from our own toolchain's
-binitfini output, 2026-12-09; the AIX loader finds it by the symbol):

- u32 +8: offset of the init descriptor slot (0 = none); u32 +12: fini;
- each slot: the **relocated** address of a function descriptor
  {entry, TOC, env} — the slots carry their own R_POS loader relocations,
  so after the loader applies relocations the slot word IS the runtime
  descriptor address (add the section delta again and you fault);
- +0x20/+0x40: name-string offsets; +0x58: the names.

A constructor attribute emits `__sinit<prio>_<hash>` csects; the linker
(-binitfini / -bcdtors collection) wires `__aixkit_sinit`/`__aixkit_sterm`
into the table. Calling an entry = an indirect call through the descriptor
(the fnptr-is-descriptor convention above). **Caveat (observed 2026-12-09):
clang drops unused static constructors at -O1+ and constant-folds simple
ones** — a -O2 -shared module can carry NO `__rtinit` yet still print the
constructor's side-effect value (greet's "init=42" was a compile-time
constant, not evidence the ctor ran). Constructor verification needs -O0
modules (the M2 kmod2/kmod3 probes; tests/runtime/shlib builds at -O2,
so it is not one).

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

**M2 update (probe kblock-call, VM-verified): the block entries are NOT
black-box callable** — the loader-module region is mapped read-only and
the entry prologues write through r2 at entry-specific offsets; no entry
is identified with contract-level confidence, and `/unix` kload poisons
the process. The M2 ruling (docs/abi/aixlibc.md § Loader interface): the
system-loader-entry and kload routes are rejected; aixlibc implements the
loader API itself (mini-loader). The `+0` identification above was a
hypothesis from the pre-M2 mapping, superseded by the negative result.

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
| `incinterval(id, value, ovalue)` | `itimerstruc_t` {interval @0, value @16}, each {i64 s, i32 ns} |
| `setuidx/setgidx(which, id)` | `ID_EFFECTIVE` 1, `ID_REAL` 2, `ID_SAVED` 4 |
| `socketpair`, `shutdown` | as Linux (ksh93 builds pipes from socket pairs) |

`siginfo_t` (64 bytes): `si_signo` 0, `si_errno` 4, `si_code` 8, `si_pid` 12,
`si_uid` 16, `si_status` 20. AIX signal numbers: sysroot/abi/macros.facts.
