/* Uses libc data and varargs functions, plus an aio member. */
extern int printf(const char *, ...);
extern char **environ;
extern int errno;
extern int aio_read64(void *);
int main(int argc, char **argv) {
    printf("%s: %d args, env[0]=%s errno=%d\n", argv[0], argc, environ[0], errno);
    return argc > 99 ? aio_read64(0) : 0;
}
