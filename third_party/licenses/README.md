# Third-party licence texts

The release tarball of `build/aixkit` redistributes binaries built from these
components; each component's licence text is bundled here verbatim so the
tarball can ship them alongside. The project's own code is MIT (see the
`LICENCE` file at the repo root); these texts cover the third-party parts only.

| File | Component (as shipped) | Licence | Source text |
|---|---|---|---|
| `binutils-COPYING3` | GNU binutils 2.47, AIX target (`libexec/aixkit/binutils`) | GPL-3.0-or-later | `COPYING3` from the binutils-2.47 source tarball |
| `binutils-libiberty-COPYING.LIB` | libiberty, statically linked into the binutils tools above | LGPL-2.0-or-later (see note) | `libiberty/COPYING.LIB` from the same tarball |
| `binutils-zlib-LICENSE` | zlib, bundled in the binutils source and statically linked into the binutils tools above | Zlib | `zlib/LICENSE` from the same tarball |
| `llvm-libcxx-LICENSE.TXT` | libc++ (`usr/lib/libc++.a`, `libc++experimental.a`, headers in `opt/IBM/openxlCSDK/include/c++/v1`) | Apache-2.0 WITH LLVM-exception | `LICENSE.TXT` from the libcxx 18.1.8 component tarball |
| `llvm-libcxxabi-LICENSE.TXT` | libc++abi (`usr/lib/libc++abi.a`) | Apache-2.0 WITH LLVM-exception | `LICENSE.TXT` from the libcxxabi 18.1.8 component tarball |
| `llvm-libunwind-LICENSE.TXT` | libunwind (merged into `libc++abi.a`) | Apache-2.0 WITH LLVM-exception | `LICENSE.TXT` from the libunwind 18.1.8 component tarball |
| `llvm-compiler-rt-LICENSE.TXT` | compiler-rt builtins (`usr/lib/libgcc.a`, `libgcc_s.a`) | Apache-2.0 WITH LLVM-exception | `LICENSE.TXT` from the compiler-rt 18.1.8 source tarball |
| `musl-COPYRIGHT` | musl 1.2.6-derived headers and libm (`usr/lib/libm.a`, sysroot headers) | MIT | `COPYRIGHT` from the musl-1.2.6 tarball (identical to `third_party/musl/COPYRIGHT`) |

Notes:

- The binutils source headers license the package "version 3 of the [GPL], or
  (at your option) any later version"; `binutils-COPYING3` is the canonical
  GPLv3 text (verified byte-identical to <https://www.gnu.org/licenses/gpl-3.0.txt>
  apart from two `http:` vs `https:` URLs). No separate runtime/linking
  exception ships with binutils 2.47.
- libiberty is mixed per file: some files are GPL-2.0-or-later, others
  LGPL-2.0-or-later. The "or later" chain means `binutils-COPYING3` also
  covers the GPL-licensed libiberty files; `binutils-libiberty-COPYING.LIB`
  (LGPL 2.1) is the text for the LGPL-licensed ones.
- The four LLVM `LICENSE.TXT` files differ only in the library name on the
  dual-licence line (and one copyright year in compiler-rt's); each is the
  Apache-2.0 WITH LLVM-exception text for its component.
- GPL binutils also requires a source-availability statement for the binaries
  it ships; that statement is the `NOTICE` file at the repository root (which
  the tarball bundles). The binutils sources are the unmodified GNU 2.47
  release plus the patches in `tools/patches/binutils-*.patch`; `NOTICE`
  gives the download URL, the pinned sha256 and the patch list, and
  `tools/mktarball.sh` bundles the patches and stamps the commit.

All texts are standard public licences, extracted verbatim from the downloaded
upstream sources — no IBM material is involved (see `docs/PROVENANCE.md`).