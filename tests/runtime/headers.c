#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <pthread.h>
#include <time.h>
static void *hello(void *arg) { printf("thread says %s\n", (char *)arg); return NULL; }
int main(int argc, char **argv) {
    struct stat st;
    if (stat(argv[0], &st) == 0)
        printf("%s: %lld bytes, mode %o, mtime %lld.%09d\n", argv[0], (long long)st.st_size,
               (unsigned)(st.st_mode & 07777), (long long)st.st_mtim.tv_sec, st.st_mtim.tv_nsec);
    if (open("/nonexistent", O_RDONLY) < 0) printf("open failed: errno=%d (%s)\n", errno, strerror(errno));
    pthread_t t; pthread_create(&t, NULL, hello, "hi"); pthread_join(t, NULL);
    char *s = malloc(32); strcpy(s, "heap ok"); puts(s); free(s);
    fprintf(stderr, "MB_CUR_MAX=%d time=%ld\n", (int)MB_CUR_MAX, (long)time(NULL));
    return EXIT_SUCCESS;
}
