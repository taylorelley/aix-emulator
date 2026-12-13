# Probe spec; measured against the AIX 7.2 TL4 SP2 reference (private/sysroot). Interface facts only; see docs/PROVENANCE.md.
include <ctype.h>
include <sys/localedef.h>
value _ISSPACE
value _ISPRINT
value _ISCNTRL
value _ISUPPER
value _ISLOWER
value _ISALPHA
value _ISDIGIT
value _ISPUNCT
value _ISXDIGIT
value _ISBLANK
offsetof _LC_ctype_t mask
sizeof _LC_ctype_t
value __builtin_offsetof(__typeof__(*__lc_ctype_ptr), obj)
sizeof _LC_ctype_objhdl_t
