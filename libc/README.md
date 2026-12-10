# aixlibc

An open-source C library for 64-bit AIX: a replacement for IBM's
`libc.a(shr_64.o)` (and `libiconv.a(shr4_64.o)`) that unmodified AIX programs
load at run time. With it, AIX programs run under `aixemu` on Linux with no
IBM files at all; IBM's own `ls`, `ksh93` and `make` run on it as well, both under aixemu and
on a real AIX 7.2 system (via `LIBPATH`).

    libc/build.sh          # -> build/libc/libc.a, build/libc/libiconv.a
    tests/libc/run.sh      # build, then run programs on it under aixemu
    AIXEMU_LIB=build/libc aixemu/aixemu PROGRAM [ARG]...

## How it is built

- **musl 1.2.6** (MIT; `build/src/musl-1.2.6`, fetched by
  `tools/import-musl.sh`) provides almost all of the C library. It is compiled
  against the open sysroot's AIX-layout headers, so struct layouts and
  constants (errno values, `O_*`, signal numbers, `struct stat`, ...) are AIX's.
  `patch-stage.py` makes the few source edits that AIX's layouts need
  (no `tm_gmtoff`, AIX locale category numbers, `regex_t` storage, ...).
- **The kernel boundary** is `src/aix/syscall.c`: musl's system-call requests
  are served by AIX kernel calls imported from `/unix` (`unix.imp`), the same
  interface IBM's libc uses. The 574 kernel calls that AIX's libc simply
  re-exports (`close`, `kill`, `mmap`, ...) are re-exported unchanged.
- **AIX-specific interfaces** are original code in `src/aix/`:
  - `stdio.c`: AIX's 88-byte `FILE` and `_iob[]`, mapped onto musl streams
    (programs' inline `getc`/`putc` reach `__filbuf`/`__flsbuf`);
  - `locale.c`: the `__lc_ctype`/`__lc_charmap` data that AIX's `<ctype.h>`
    and `MB_CUR_MAX` macros read; `%sD`/`%sT` in `strftime`;
  - `setjmp.c`: the `__setjmp` table used by IBM's static setjmp stubs;
  - `compat.c`: large-file and `*64` names, `stat64x`, AIX user-database and
    security calls, BSD signals, AIX atomics, floating-point control, ...;
  - `start.c`: `__mod_init`, errno, environ, and exit-time module termination.
- Files under `src/<dir>/` replace musl's file of the same path — except
  `src/aix/users.c`, which replaces SIX musl passwd/group readers by
  dropping them from the build (`libc/build.sh`'s drop list; the build
  links all objects directly, so a same-path override would be a
  duplicate-definition link error, not a replacement).

Facts it relies on are in `docs/abi/aixlibc.md` and `abi/aixlibc.facts`
(measured with `tools/abicheck.py abi/aixlibc.spec --sysroot private/sysroot`).

## Status

- Exports 1,451 of the 3,148 names AIX's `libc.a(shr_64.o)` exports;
  `build/libc/missing` lists the rest. The 586 names used by the 67 64-bit
  IBM programs in the reference set are covered except AIX-internal ones
  (security databases, `__x*` locale-object variants, C++ runtime hooks).
- Single-threaded inside: no libpthreads integration yet.
- `dlopen`/`load` are not connected to the system loader yet.
- Only the C/POSIX and UTF-8 locales (musl's); AIX locale modules are not used.
- Sockets go to the kernel's socket calls; not yet exercised.
- 64-bit only.

`libc.a` here is for running programs. Programs are still linked against the
link-only stubs in the open sysroot (`build/sysroot/usr/lib/libc.a`), which
list every AIX export.

## Licensing

Files taken or adapted from musl (`arch/aix/atomic_arch.h`, `reloc.h`,
`bits/syscall.h`, `src/exit/exit.c`, and musl's sources compiled at build time)
are under musl's MIT licence, `third_party/musl/COPYRIGHT`. The rest is
original to this project.
