/* compiler-rt builtins (libgcc.a): 128-bit division/modulo and float conversion. */
#include <stdio.h>
int main(int argc, char **argv) {
    volatile __int128 a = (__int128)argc << 100, b = 12345;   /* argc == 1 */
    __int128 q = a / b, r = a % b;
    int ok = q * b + r == a && r >= 0 && r < b;
    double d = (double)a;
    ok &= d == 1267650600228229401496703205376.0 && (__int128)d == a;
    unsigned __int128 u = ~(unsigned __int128)0;
    ok &= u / 3 * 3 + u % 3 == u;
    printf("%s int128 (q=%llu...)\n", ok ? "OK" : "FAIL", (unsigned long long)(q >> 64));
    return ok ? 0 : 1;
}
