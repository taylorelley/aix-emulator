/*
 * libc.a static member: string/memory functions that the shared libc member
 * (shr_64.o) does not export under their plain names on AIX 7.2.
 *
 * AIX supplies these as kernel "millicode" re-exported by libc
 * (___memmove64, ___strcmp64, ...); IBM compilers reach them via builtins in
 * <string.h>, while clang emits plain calls for explicit uses. Original code.
 * Built with -ffreestanding so the compiler cannot turn these into self-calls.
 */
typedef unsigned long size_t;

extern void *___memmove64(void *, const void *, size_t);

void *memcpy(void *d, const void *s, size_t n) { return ___memmove64(d, s, n); }
void *memmove(void *d, const void *s, size_t n) { return ___memmove64(d, s, n); }
void bcopy(const void *s, void *d, size_t n) { ___memmove64(d, s, n); }

int strcmp(const char *a, const char *b)
{
    const unsigned char *p = (const unsigned char *)a, *q = (const unsigned char *)b;
    while (*p && *p == *q) { p++; q++; }
    return *p - *q;
}

char *strcpy(char *d, const char *s)
{
    char *r = d;
    while ((*d++ = *s++)) {}
    return r;
}

char *strncpy(char *d, const char *s, size_t n)
{
    size_t i = 0;
    for (; i < n && s[i]; i++) d[i] = s[i];
    for (; i < n; i++) d[i] = 0;
    return d;
}

char *strcat(char *d, const char *s)
{
    char *e = d;
    while (*e) e++;
    while ((*e++ = *s++)) {}
    return d;
}

char *strncat(char *d, const char *s, size_t n)
{
    char *e = d;
    while (*e) e++;
    while (n-- && *s) *e++ = *s++;
    *e = 0;
    return d;
}
