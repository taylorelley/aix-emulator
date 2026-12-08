#include <stdio.h>
#include <stdlib.h>
long thread_create(int, int);
int thread_setstate(long, void *, void *);
void thread_terminate(void);
int kclose(int) __asm__("close");
extern int errno;
static volatile int done; static int myerr = -1; static int *cell = &myerr; static volatile long r13v;
static void fn(long a){ int r = kclose(-1); unsigned long t; __asm__("mr %0,13":"=r"(t)); r13v=t; done = r; thread_terminate(); }
int main(void){ setvbuf(stdout,0,_IONBF,0);
  long tid=thread_create(0,0); unsigned char *ts=calloc(1,904); unsigned long *g=(void*)ts;
  char *stk=malloc(1<<16); void **d=(void**)fn;
  g[1]=((unsigned long)stk+(1<<16)-256)&~15UL; g[2]=(unsigned long)d[1]; g[13]=0x1234567800; *(unsigned long*)(ts+264)=(unsigned long)d[0];
  *(int***)(ts+576)=&cell; errno=0;
  thread_setstate(tid,ts,0);
  while(!done) ;
  printf("worker close(-1) -> %d; myerr=%d main errno=%d r13=%#lx\n", done, myerr, errno, r13v); return 0; }
