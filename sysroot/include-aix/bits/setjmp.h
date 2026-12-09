/* AIX 32-bit setjmp storage, measured on AIX 7.2 TL4 SP2:
 * sizeof(jmp_buf) = 256 bytes, alignment 4 (sysroot/abi/abi32/setjmp.facts).
 * The 64-bit musl powerpc64 form uses __int128, which does not exist on the
 * 32-bit target. mkheaders.sh selects this file only for the 32-bit tree. */
typedef int __jmp_buf[64];