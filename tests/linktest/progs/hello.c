/* Minimal program: depends only on libc's write() and exit(). */
extern long write(int, const void *, unsigned long);
int main(int argc, char **argv) {
    static const char msg[] = "hello from a Linux-linked AIX binary\n";
    write(1, msg, sizeof msg - 1);
    return argc - 1;
}
