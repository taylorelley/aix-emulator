/*
 * aixkit libm: <fenv.h> for 64-bit AIX on POWER. Original implementation.
 * The FPSCR holds sticky exception bits (FE_* masks, bits 0x02000000..
 * 0x20000000 with FX summary 0x80000000 and VX 0x20000000-ish invalid
 * details) and the rounding mode in its low two bits (RN: 0 nearest,
 * 1 toward zero, 2 +inf, 3 -inf). AIX numbers the rounding modes differently
 * (FE_TOWARDZERO 0, FE_TONEAREST 1), so modes are translated.
 */
#include <fenv.h>

const fenv_t __fe_def_env = { FE_TONEAREST, 0, 0, 0, 0 };

#define INVALID_DETAILS 0x01f80700u   /* VXSNAN..VXCVI: cleared with FE_INVALID */
#define FX              0x80000000u

static unsigned get_fpscr(void)
{
	union { double d; unsigned long u; } v;
	__asm__ volatile("mffs %0" : "=f"(v.d));
	return (unsigned)v.u;
}

static void set_fpscr(unsigned x)
{
	union { double d; unsigned long u; } v = { .u = x };
	__asm__ volatile("mtfsf 255,%0" : : "f"(v.d));
}

/* AIX mode <-> FPSCR RN: swap 0 and 1. */
static unsigned to_hw(int m)   { return m == FE_TONEAREST ? 0 : m == FE_TOWARDZERO ? 1 : (unsigned)m; }
static int from_hw(unsigned r) { return r == 0 ? FE_TONEAREST : r == 1 ? FE_TOWARDZERO : (int)r; }

int feclearexcept(int mask)
{
	unsigned m = (unsigned)mask & FE_ALL_EXCEPT;
	if (m & FE_INVALID)
		m |= INVALID_DETAILS;
	unsigned f = get_fpscr() & ~m;
	if (!(f & (FE_ALL_EXCEPT | INVALID_DETAILS)))
		f &= ~FX;
	set_fpscr(f);
	return 0;
}

int feraiseexcept(int mask)
{
	unsigned m = (unsigned)mask & FE_ALL_EXCEPT;
	if (m & FE_INVALID)
		m |= 0x00000400u;              /* VXSOFT: software-requested invalid */
	if (m)
		set_fpscr(get_fpscr() | m | FX);
	return 0;
}

int fetestexcept(int mask)
{
	return (int)(get_fpscr() & (unsigned)mask & FE_ALL_EXCEPT);
}

int fegetexceptflag(fexcept_t *f, int mask)
{
	*f = get_fpscr() & (unsigned)mask & FE_ALL_EXCEPT;
	return 0;
}

int fesetexceptflag(const fexcept_t *f, int mask)
{
	unsigned m = (unsigned)mask & FE_ALL_EXCEPT;
	feclearexcept((int)m);
	return feraiseexcept((int)(*f & m));
}

int fegetround(void)
{
	return from_hw(get_fpscr() & 3);
}

int fesetround(int mode)
{
	if (mode < 0 || mode > 3)
		return -1;
	set_fpscr((get_fpscr() & ~3u) | to_hw(mode));
	return 0;
}

int fegetenv(fenv_t *e)
{
	unsigned f = get_fpscr();
	*e = (fenv_t){ (unsigned short)from_hw(f & 3), f, f & 0xf8u, 0, 0 };
	return 0;
}

int fesetenv(const fenv_t *e)
{
	unsigned f = e == FE_DFL_ENV ? 0 : e->fpstat;
	f = (f & ~3u) | to_hw(e == FE_DFL_ENV ? FE_TONEAREST : e->rmode);
	set_fpscr(f);
	return 0;
}

int feholdexcept(fenv_t *e)
{
	fegetenv(e);
	set_fpscr(get_fpscr() & ~(FE_ALL_EXCEPT | INVALID_DETAILS | FX | 0xf8u));  /* clear flags, disable traps */
	return 0;
}

int feupdateenv(const fenv_t *e)
{
	int raised = fetestexcept(FE_ALL_EXCEPT);
	fesetenv(e);
	return feraiseexcept(raised);
}
