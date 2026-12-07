#include <stdio.h>
int greet_count;
static int initialized;
__attribute__((constructor)) static void init(void) { initialized = 42; }
int greet(const char *who) { greet_count++; return printf("hello %s from libgreet (init=%d)\n", who, initialized); }
