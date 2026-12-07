/* libc.a static member: llabs (static code on AIX, not exported by shr_64.o). */
long long llabs(long long x) { return x < 0 ? -x : x; }
