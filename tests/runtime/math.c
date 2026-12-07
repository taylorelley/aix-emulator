/* libm from musl sources + aixkit fenv: values, rounding modes, exceptions. */
#include <fenv.h>
#include <math.h>
#include <complex.h>
#include <stdio.h>
static int close_to(double a, double b) { return fabs(a - b) <= 1e-12 * (fabs(b) + 1); }
int main(int argc, char **argv) {
    volatile double one = argc, zero = argc - 1;            /* defeat constant folding */
    int ok = 1;
    ok &= close_to(sin(M_PI / 6 * one), 0.5) && close_to(exp(one), M_E) && close_to(pow(2, 10 * one), 1024);
    ok &= close_to(sqrt(2 * one), M_SQRT2) && close_to(lgamma(5 * one), log(24));
    double complex z = cexp(I * M_PI * one);
    ok &= close_to(creal(z), -1) && fabs(cimag(z)) < 1e-12;
    ok &= fegetround() == FE_TONEAREST;
    ok &= fesetround(FE_UPWARD) == 0 && rint(0.5 * one) == 1.0;
    ok &= fesetround(FE_DOWNWARD) == 0 && rint(1.5 * one) == 1.0;
    fesetround(FE_TONEAREST);
    feclearexcept(FE_ALL_EXCEPT);
    volatile double r = one / zero; (void)r;
    ok &= fetestexcept(FE_DIVBYZERO) != 0 && fetestexcept(FE_INEXACT) == 0;
    printf("%s math (sin=%.3f cexp=%.3f%+.3fi)\n", ok ? "OK" : "FAIL", sin(M_PI / 6), creal(z), cimag(z));
    return ok ? 0 : 1;
}
