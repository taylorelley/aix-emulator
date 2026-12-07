/* crt0 contract: argc/argv/envp from r14-r16, environ, exit status from main. */
extern int printf(const char *, ...);
extern char **environ;
extern char *getenv(const char *);
extern int strcmp(const char *, const char *);
int main(int argc, char **argv, char **envp) {
    int ok = 1;
    ok &= printf("argc=%d argv[0]=%s argv[1]=%s\n", argc, argv[0], argc > 1 ? argv[1] : "(none)") > 0;
    ok &= argc == 3 && strcmp(argv[1], "alpha") == 0 && strcmp(argv[2], "beta") == 0;
    ok &= envp == environ;
    ok &= getenv("AIXKIT_TEST") && strcmp(getenv("AIXKIT_TEST"), "yes") == 0;
    printf("%s args\n", ok ? "OK" : "FAIL");
    return ok ? 42 : 1;   /* caller checks for 42 */
}
