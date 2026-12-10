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
- M4 findings (probe kload0 on the VM; iteration under aixemu against IBM
  libc, which identified the two entries that matter):
  - `+0` = the runtime load, shape `(path, flags, ptr, block)`; returns
    the module's **data base**, idempotent, missing module → -1/ENOENT 2
    (the M2-observed `load` contract). `flags` observed `0x100` for
    `load()` and `0x1010380` for dlopen's path (`L_LOADMEMBER` 0x100 set);
    `ptr` is NULL. aixemu implements it (XCOFF map/relocate via the
    load-time machinery, no load-time state clobbered).
  - `+16` = a **check/query**: shape `(2, <libc-internal buffer>, 0x1000,
    block)`, exactly one call per `dlopen`; **returning 0 lets dlopen
    proceed to `+0`**. The buffer is not a loadquery output (filling it
    with `ld_info` records makes IBM libc fault) — matches M2's
    "not loadquery" ruling. The reading "check/query" is an interpretation
    of the observed cmd=2 only; other commands were not exercised
    *(assumed)*.
  - `+80` (terminate) is exit-time only: a program ending in `_exit()`
    produces 0 calls; a normal return produces 1.
  - **Bounded gap:** under aixemu, `dlopen` of an IBM-libc guest advances
    past `+16` and `+0` (the module loads) but does not complete: the
    post-load callbacks `+72`/`+104`/`+24` run a loadquery-style doubling
    loop (argument doubling past 2³¹, heap growth, ending ENOMEM/ENOSYS)
    that is not gated by any return value tried. `load()` works; full
    `dlopen` does not (hypothesis list in the M4 task report). Block
    words +0/+32/+56/+64 (zero under aixemu, nonzero on AIX) are proven
    NOT to gate dlopen (VM zeroing experiment) — fidelity only.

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

## Low memory (M4, probe ksigctx on the VM)

On AIX, reads at 0x0, 0x1000, 0x30000, 0x100000 and 0x1000000 all succeed
(values: non-zero garbage at 0x30000/0x100000); only 0xdead0000 faults —
readable low memory is ≥ 16 MiB. aixemu maps the window 0x0–0x2000000
(32 MiB, RWX, zero-filled — AIX garbage not reproduced) with a fallback to
the old 128 KB page-0 region if the mapping collides.

## Signals: delivery context (M4, probe ksigctx on the VM)

Fault delivery (SIGSEGV/SIGILL/SIGTRAP from guest execution) carries an
AIX-shaped context:

- **ucontext fill contract:** the guest's `ucontext_t` (688 bytes) is
  filled from the fault frame: `gpr[0..31]`, `iar`, `lr`, `msr`, `cr`
  (plus `ctr`/`xer` — same struct, faithful context). Measured from the
  ucontext pointer: `gpr[i]` @48+8i, `msr` @304, `iar` @312, `lr` @320,
  `ctr` @328, `cr` @336, `xer` @340 (offsets per `sysroot/abi/
  sigcontext.facts`). The ucontext describes the fault context: `sp`
  stays the fault-time sp even when the handler runs on an alternate
  stack. Non-fault delivery (kill/raise/pthread_kill) is unchanged.
- **Fault vs sent signal:** a fault-type signal is treated as a fault
  only when the host si_code is kernel-generated (> 0); the same signal
  sent with kill/raise/tgkill keeps the sender fields (si_pid/si_uid).
- **Context edits:** when the handler returns, its `ucontext_t`
  (`gpr[0..31]`, `iar`, `lr`, `ctr`, `cr`, `xer`; not `msr`) is copied
  back to the host frame, so editing `iar` resumes there (probe ksigctx
  P9; the AIX side is *(assumed)* until P9 is run on the VM).
- **SA_RESETHAND** stays on the host action: the host restores SIG_DFL
  on delivery, and the `_sigaction` readback shows SIG_DFL to match.
- **si_code values** (AIX namespace, VM-observed; Linux passes 1/1/1):
  SIGSEGV → **50** (`SEGV_MAPERR`), SIGILL → **30** (`ILL_ILLOPC`),
  SIGTRAP → **8**. SIGBUS/SIGFPE have no VM-observed AIX codes; the
  Linux codes pass through *(assumed)*.
- **Fault address at siginfo offset +24** (`si_addr`, 64-bit big-endian
  word). The `si_pid`/`si_uid` slots (offsets 12/16) are NOT used for
  faults — left zero.
- **Default action = die by signal** (VM: raw status WIFSIGNALED,
  WTERMSIG 11). aixemu keeps its report line (`aixemu: signal N at pc
  ...`, a debug value AIX does not print) and then restores SIG_DFL and
  re-raises, so a waiting parent sees a signal death, not
  `exit(128+sig)`.

## sigaltstack (`stack_t` layout, M4)

AIX `stack_t` (40 bytes) is `{void *ss_sp @0; unsigned long ss_size @8;
int ss_flags @16}` — **Linux ppc64's is `{ss_sp @0; int ss_flags @8;
size_t ss_size @16}`** (qemu `target_sigaltstack`): the field order
differs. Passing the guest struct through to the host's `sigaltstack`
makes the host read `ss_size` from the guest's zeroed `ss_flags`/pad →
size 0 → **ENOMEM on every install** (big-endian: a 64-bit `ss_size`
< 2³² puts its zero high word where the host reads `ss_flags`). Flag
values agree (SS_ONSTACK 1, SS_DISABLE 2); aixemu converts the layout at
the kernel-call boundary and back. The query form (`ss = NULL`) and the
disable form are layout-independent.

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
`si_uid` 16, `si_status` 20, `si_addr` 24 (the fault address, 64-bit
big-endian; M4/ksigctx). AIX signal numbers: sysroot/abi/macros.facts.

## System information (M4, probe ksysinfo on the VM)

- **uname policy:** `sysname` = `AIX`, `release` = `2`, `version` = `7`,
  `machine` = `000000000000` (the VM's value; retires the hardcoded
  `00FA00000000`, which came from real POWER hardware). `nodename` /
  `gethostname` = **`aixemu`** — the guest has no AIX hostname of its own
  and the Linux host name must not leak — overridable via the environment
  variable **`AIXEMU_NODENAME`** (truncated to 31 chars + NUL for uname's
  `char[32]` field). The host hostname is not read at all.
- **`_system_configuration`:** ~25 nonzero words in offsets 0..255 on the
  VM (AIX 7.2, full dump in the M4 fact record; the table lives in
  `aixemu/kernel.c` `syscfg_words[]`, values verbatim from the VM dump).
  Clock-derived fields stay computed: `rtc_type` @+96 = 2, `Xint` @+116
  and `Xfrac` @+120 (under qemu-ppc64 mftb is already ns, so 1/1 — not
  the VM's 125/64). `_system_TB_config[0]` = realtime−monotonic offset
  (runtime); `[1]` = `0x6b18ff7e`, the VM-observed nonzero — what it
  encodes was not identified *(assumed)*. Which words IBM libc actually
  reads is not established; the table is fidelity, not a proven fix.
- **`sysconfig`** (kernel call, null args): cmds 8/11/14 → 0; observed
  commands 0..15 otherwise → -1 with AIX errnos (0→22, 1→2, 2→2, 3→14,
  4→22, 5→22, 6→19, 7→14, 9→22, 10→22, 12→28, 13→14, 15→28). Unobserved
  commands → -1/ENOSYS *(assumed)*.
- **`read_sysconfig`** (kernel call): `(0,0,0,0)` → r=22, errno
  untouched; `(buf,256,0,0)` → r=0, buffer untouched. Other shapes →
  -1/ENOSYS *(assumed)*. IBM libc's init calls
  `read_sysconfig(ptr,14,24,0)` (buffer shape) and tolerates failure —
  under aixemu it now succeeds.
- `sysconf(_SC_NPROCESSORS_CONF/ONLN)` under aixemu are host-derived
  (VM: 4/4) — deferred, documented minor.
