/*
 * aixkit: <fenv.h> bits for 64-bit AIX (replaces musl's powerpc64 bits/fenv.h).
 * Values and fenv_t layout measured against AIX 7.2 (FE_TONEAREST is 1 and
 * FE_TOWARDZERO 0 on AIX, unlike the FPSCR RN encoding). Exception flags are
 * the FPSCR sticky bits. fenv_t is 20 bytes. Implemented in libm (fenv.o).
 */
#define FE_TOWARDZERO	0
#define FE_TONEAREST	1
#define FE_UPWARD	2
#define FE_DOWNWARD	3

#define FE_INEXACT	0x02000000
#define FE_DIVBYZERO	0x04000000
#define FE_UNDERFLOW	0x08000000
#define FE_OVERFLOW	0x10000000
#define FE_INVALID	0x20000000

#define FE_ALL_EXCEPT	0x3e000000

typedef unsigned int fexcept_t;

typedef struct {
	unsigned short rmode;      /* AIX rounding mode constant */
	unsigned int fpstat;       /* FPSCR image */
	unsigned int trapstate;
	unsigned int reserved1;
	unsigned int reserved2;
} fenv_t;

extern const fenv_t __fe_def_env;
#define FE_DFL_ENV	(&__fe_def_env)
