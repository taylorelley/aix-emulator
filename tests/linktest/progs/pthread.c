/* libs: -lpthreads */
extern int pthread_self(void);
extern int pthread_create(void *, const void *, void *(*)(void *), void *);
extern int pthread_join(unsigned long, void **);
static void *worker(void *p) { return p; }
int main(void) {
    unsigned long t;
    pthread_create(&t, 0, worker, 0);
    pthread_join(t, 0);
    return pthread_self() == 0;
}
