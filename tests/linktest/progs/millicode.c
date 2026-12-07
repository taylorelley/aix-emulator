/* Implicit copies/clears lower to AIX millicode (___memmove64, ___bzero64),
 * which libc re-exports from the kernel as absolute (XO) symbols. */
struct big { char b[300]; };
void copy(struct big *d, const struct big *s) { *d = *s; }
void zero(struct big *d) { __builtin_memset(d, 0, sizeof *d); }
int main(void) { struct big a, b; zero(&a); copy(&b, &a); return b.b[0]; }
