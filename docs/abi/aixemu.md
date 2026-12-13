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

## `__rtinit` (module initialisation table)

The program image's loader section may define `__rtinit` (XTY_LD loader
data): the `-binitfini` init/fini table that `-bcdtors` links record the
static constructors in (aixkit's emulation and AIX ld use the same
convention). Layout, offsets 32-bit: `+8` the init entry's offset from the
table (0: none), `+0xC` the fini entry's, `+0x10` the function descriptor
size (16). An entry is `{function descriptor address -- relocated at
load, name offset, flags}`. The exec initialisation routine runs the init
entry before `main`; termination runs the fini entry at exit, via the
loader block's +80 callback. Observed: init before `main` verified by the
AIX VM `ctors` test (and under aixemu after the fix); IBM-linked binaries
(ls, ksh93, make) do not define `__rtinit`. Layout per the `-binitfini`
convention (binutils' AIX backend); the fini-at-exit half is *(assumed)*
from that convention and the +80 contract, not yet VM-verified.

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
| `incinterval(id, value, ovalue)` | `itimerstruc_t` {interval @0, value @16}, each {i64 s, i32 ns}; at 32-bit {interval @0, value @8}, each `timestruc_t` {i32 s, i32 ns} (abi32.md) |
| `setuidx/setgidx(which, id)` | `ID_EFFECTIVE` 1, `ID_REAL` 2, `ID_SAVED` 4 |
| `socketpair`, `shutdown` | as Linux (ksh93 builds pipes from socket pairs) |
| socket calls | see "Socket kernel calls" below |

## Socket kernel calls

Implemented over Linux syscalls (qemu-ppc64 user mode, powerpc numbers from
the staged musl headers): `socket` `bind` `listen` `connext` `accept1`
`ngetsockname` `ngetpeername` `setsockopt` `getsockopt` `_esend` `_erecv`
`_esendto` `_enrecvfrom` `_esendmsg` `_enrecvmsg`, plus `socketpair`
`shutdown` (earlier) and `getsockname` `getpeername` — libc passes those
two through from the kernel as AIX does; treated as the n-variants
*(assumed; the VM probes cover the n-variants only)*.

- **sockaddr**: AIX is `{u8 sa_len, u8 sa_family, ...}`, Linux
  `{u16 sa_family (big-endian), ...}`; every family is < 256 on both.
  `AF_INET6` differs (AIX 24, Linux 10; macros.facts) and is translated in
  the `socket` domain and in the family byte of input and output
  addresses; `AF_UNSPEC`/`AF_UNIX`/`AF_INET` (0/1/2) are equal; other
  families pass through untranslated.
  Input addresses (bind/connext/sendto/sendmsg `msg_name`) are converted
  into a stack copy — the caller's buffer is not modified; output addresses
  (accept1/ngetsockname/ngetpeername/recvfrom/recvmsg) get the `sa_len`
  byte restored to the actual length (BSD convention; VM probe: len=16
  in/out). Output writes stay within the caller's length (a zero-length
  buffer is not touched). A `sockaddr_un` addrlen is capped to Linux's
  110 bytes (Linux rejects a larger one with EINVAL; an AIX `sockaddr_un`
  is 1025).
- **msghdr**: the layouts DIFFER. AIX is 48 bytes (msg_iovlen `int` at
  +24, msg_controllen `unsigned` at +40, msg_flags `int` at +44); the
  kernel/qemu struct is 56 bytes (msg_iovlen 8 bytes at +24,
  msg_controllen 8 bytes at +40, msg_flags at +48 — proven by musl's
  `__pad1`/`__pad2` split with sendmsg.c zeroing the pads, and by qemu's
  `target_msghdr`). Passing the AIX struct through would make the kernel
  read `(controllen<<32)|flags` as msg_controllen and write msg_flags 4
  bytes past the struct (observed: SIGSEGV). aixemu converts: it
  zero-extends iovlen/controllen, moves flags +44→+48, and after recvmsg
  copies namelen/controllen/flags back to the AIX offsets. Control
  messages beyond this plumbing are out of scope: SCM_RIGHTS is untested,
  an AIX cmsghdr is 12 bytes vs qemu's 16-byte target_cmsghdr, and qemu
  skips cmsg conversion below 16 bytes.
- `_ensendmsg` and `_erecvmsg` are imported by AIX's libc but are not in
  kernel.h (our libc never binds them); unimplemented — not a gap.
- **options**: AIX `SO_*` numbers differ from Linux (sysroot `sys/socket.h`
  AIX-marked values); aixemu translates them to the powerpc64 numbers
  (`SO_REUSEADDR` 4→2, `SO_KEEPALIVE` 8→9, `SO_TYPE` 4104→3, `SO_ERROR`
  4103→4, `SO_RCVTIMEO` 4102→18, `SO_TIMESTAMPNS` 4106→35, ...; powerpc64
  differs from generic Linux for `SO_RCVLOWAT`..`SO_SNDTIMEO`, 16-19).
  `SOL_SOCKET` is 0xffff on AIX, 1 on Linux; the `IPPROTO_*` levels are
  identical, and only `SOL_SOCKET` options are translated (protocol-level
  options such as `TCP_MAXSEG` 2 pass through). Unknown options pass
  through. A `SO_ERROR` read-back is an errno and is translated to the AIX
  value. `getsockopt` read-backs follow
  Linux semantics (the set value); the real AIX kernel returned the option
  number for some (VM probe: `SO_REUSEADDR` val=4, `SO_KEEPALIVE` val=8) —
  recorded, not chased. Value layouts pass through: `struct timeval` is the
  same on both, and so is `struct linger` (2×int; typedefs.facts: size 8,
  align 4).
- **flags**: `MSG_OOB`/`MSG_PEEK`/`MSG_DONTROUTE` (1/2/4) are equal; the
  others differ (AIX → Linux, macros.facts vs musl `sys/socket.h`):
  `MSG_EOR` 8→0x80, `MSG_TRUNC` 16→0x20, `MSG_CTRUNC` 32→0x8,
  `MSG_WAITALL` 64→0x100, `MSG_NOSIGNAL` 256→0x4000, `MSG_WAITFORONE`
  512→0x10000. aixemu translates input flags on every send/recv call and
  `msg_flags` back after `_enrecvmsg`. Unlisted AIX input bits pass
  through unchanged; unlisted Linux output bits are dropped.
- **`_enrecvfrom` sender address**: the real AIX kernel did NOT fill it
  (VM probe: `*fromlen` stayed 0), and Linux TCP `recvmsg` does not either
  (`msg_namelen` stays 0; measured on kernel 6.14, both ends of a connected
  pair; UDP is filled by the kernel). aixemu fills it POSIX-style via a
  getpeername fallback when the kernel left it empty.
- **errno**: failures translate the Linux errno to the AIX value with the
  same mapping as every other kernel call (`kret` → `aix_errno_of`, built
  from the macros.facts header values: ECONNREFUSED 79, ENOTCONN 76,
  EADDRINUSE 67, ETIMEDOUT 78, EALREADY 56, EINPROGRESS 55, ...). VM
  observation on record: connect to a closed loopback port returned errno
  78 (ETIMEDOUT) twice on real AIX, where Linux returns ECONNREFUSED —
  provenance unresolved (genuine AIX TCP behaviour vs qemu artifact); the
  header mapping is kept.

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
