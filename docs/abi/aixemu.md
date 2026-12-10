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
`si_uid` 16, `si_status` 20. AIX signal numbers: sysroot/abi/macros.facts.
