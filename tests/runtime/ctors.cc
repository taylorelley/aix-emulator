// -bcdtors emulation via __rtinit: constructor order and destructor at exit.
extern "C" int printf(const char *, ...);
static int order[3], n;
struct A { A() { order[n++] = 2; } ~A() { printf("dtor ran\n"); } };
static A a;
__attribute__((constructor(101))) static void first() { order[n++] = 1; }
int main() {
    int ok = n == 2 && order[0] == 1 && order[1] == 2;
    printf("%s ctors (n=%d order=%d,%d)\n", ok ? "OK" : "FAIL", n, order[0], order[1]);
    return ok ? 0 : 1;
}
