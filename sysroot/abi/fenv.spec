# Probe spec; measured against the AIX 7.2 TL4 SP2 reference (private/sysroot). Interface facts only; see docs/PROVENANCE.md.
include <fenv.h>
sizeof fenv_t
sizeof fexcept_t
value FE_TONEAREST
value FE_DOWNWARD
value FE_UPWARD
value FE_TOWARDZERO
value FE_INEXACT
value FE_DIVBYZERO
value FE_UNDERFLOW
value FE_OVERFLOW
value FE_INVALID
value FE_ALL_EXCEPT
