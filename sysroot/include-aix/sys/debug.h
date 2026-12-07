/*
 * aixkit: <sys/debug.h> subset -- XCOFF traceback tables, as used by LLVM
 * libunwind / libc++abi on AIX. Bit layout from LLVM's open-source
 * llvm/BinaryFormat/XCOFF.h (TracebackTable) and IBM's public XCOFF /
 * assembler documentation; field names as quoted by libunwind; layout
 * verified against AIX 7.2 TL4 (tools: build/probe tbcheck). Big-endian
 * bitfields are allocated most-significant bit first.
 */
#ifndef _SYS_DEBUG_H
#define _SYS_DEBUG_H

/* Language identifiers (tb.lang). */
#define TB_C          0
#define TB_FORTRAN    1
#define TB_PASCAL     2
#define TB_ADA        3
#define TB_PL1        4
#define TB_BASIC      5
#define TB_LISP       6
#define TB_COBOL      7
#define TB_MODULA2    8
#define TB_CPLUSPLUS  9
#define TB_RPG        10
#define TB_PL8        11
#define TB_ASM        12
#define TB_JAVA       13
#define TB_OBJC       14

/* Mandatory 8-byte part of a traceback table. */
struct tbtable_short {
	unsigned char version;
	unsigned char lang;
	unsigned globallink:1;
	unsigned is_eprol:1;
	unsigned has_tboff:1;
	unsigned int_proc:1;
	unsigned has_ctl:1;
	unsigned tocless:1;
	unsigned fp_present:1;
	unsigned log_abort:1;
	unsigned int_hndl:1;
	unsigned name_present:1;
	unsigned uses_alloca:1;
	unsigned cl_dis_inv:3;
	unsigned saves_cr:1;
	unsigned saves_lr:1;
	unsigned stores_bc:1;
	unsigned fixup:1;
	unsigned fpr_saved:6;
	unsigned longtbtable:1;
	unsigned has_vec:1;
	unsigned gpr_saved:6;
	unsigned fixedparms:8;
	unsigned floatparms:7;
	unsigned parmsonstk:1;
};

/* Optional vector extension (present when has_vec is set). */
struct vec_ext {
	unsigned vr_saved:6;
	unsigned saves_vrsave:1;
	unsigned has_varargs:1;
	unsigned vectorparms:7;
	unsigned vec_present:1;
	unsigned int vecparminfo;
};

/* Placeholder for the optional, variable-length fields that follow the
 * mandatory part (parminfo, tb_offset, hand_mask, ctl_info, name, ...);
 * only its address is meaningful. */
struct tbtable_ext {
	unsigned int parminfo;
	unsigned int tb_offset;
};

struct tbtable {
	struct tbtable_short tb;
	struct tbtable_ext tb_ext;
};

typedef struct tbtable tbtable;
#endif
