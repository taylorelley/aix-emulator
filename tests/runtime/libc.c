/* libc initialised by our crt0: malloc, stdio buffering, errno, string formatting. */
extern int printf(const char *, ...);
extern int snprintf(char *, unsigned long, const char *, ...);
extern void *malloc(unsigned long);
extern void free(void *);
extern int strcmp(const char *, const char *);
extern int open(const char *, int, ...);
extern int *_Errno(void);
int main(void) {
    int ok = 1;
    char *p = malloc(1 << 20); ok &= p != 0; if (p) { p[0] = 1; p[(1 << 20) - 1] = 2; free(p); }
    char buf[64]; snprintf(buf, sizeof buf, "%d-%s-%.2f", 7, "x", 1.5);
    ok &= strcmp(buf, "7-x-1.50") == 0;
    ok &= open("/nonexistent/aixkit", 0) == -1 && *_Errno() == 2;   /* ENOENT */
    printf("%s libc (%s)\n", ok ? "OK" : "FAIL", buf);
    return ok ? 0 : 1;
}
