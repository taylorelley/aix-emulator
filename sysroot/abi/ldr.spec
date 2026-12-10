# Probe spec; measured against the AIX 7.2 TL4 SP2 reference (private/sysroot). Interface facts only; see docs/PROVENANCE.md.
# AIX loader query (sys/ldr.h): struct ld_info, L_* constants.
include <sys/types.h>
include <sys/ldr.h>
sizeof struct ld_info
alignof struct ld_info
offsetof struct ld_info ldinfo_next
value sizeof(((struct ld_info *)0)->ldinfo_next)
offsetof struct ld_info ldinfo_flags
value sizeof(((struct ld_info *)0)->ldinfo_flags)
offsetof struct ld_info ldinfo_textorg
value sizeof(((struct ld_info *)0)->ldinfo_textorg)
offsetof struct ld_info ldinfo_textsize
value sizeof(((struct ld_info *)0)->ldinfo_textsize)
offsetof struct ld_info ldinfo_dataorg
value sizeof(((struct ld_info *)0)->ldinfo_dataorg)
offsetof struct ld_info ldinfo_datasize
value sizeof(((struct ld_info *)0)->ldinfo_datasize)
offsetof struct ld_info ldinfo_filename
value sizeof(((struct ld_info *)0)->ldinfo_filename)
value L_GETINFO
value L_GETMESSAGES
value L_GETLIBPATH
value L_GETXINFO
offsetof struct ld_info ldinfo_fd
