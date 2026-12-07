/* Shared libraries built with aixkit: load-time import (libgreet.a(shr_64.o),
 * with a library constructor via __rtinit) and dlopen/dlsym with RTLD_MEMBER. */
#include <dlfcn.h>
#include <stdio.h>
extern int greet(const char *);
extern int greet_count;
int main(void) {
    greet("linked"); greet("again");
    void *h = dlopen("/tmp/aixkit-runtime/libplug.a(shr_64.o)", RTLD_NOW | RTLD_MEMBER);
    if (!h) { printf("dlopen failed: %s\n", dlerror()); return 1; }
    int (*plug)(int) = (int (*)(int))dlsym(h, "plug");
    int r = plug ? plug(20) : -1;
    printf("%s shlib (greet_count=%d plug(20)=%d)\n", (greet_count == 2 && r == 42) ? "OK" : "FAIL", greet_count, r);
    return (greet_count == 2 && r == 42) ? 0 : 1;
}
