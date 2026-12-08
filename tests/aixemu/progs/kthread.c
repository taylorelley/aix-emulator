#include <stdio.h>
#include <string.h>
#include <stdlib.h>
long thread_create(int, int);
int thread_setstate(long, void *, void *);
void thread_terminate(void);
long thread_self(void) __asm__("_thread_self");
static volatile int flag; static int terr; static volatile long seen_tid, seen_arg;
static void fn(long arg){ seen_arg=arg; seen_tid=thread_self(); flag=1; thread_terminate(); }
int main(void){
  setvbuf(stdout,0,_IONBF,0);
  long tid = thread_create(0, 0);
  printf("thread_create -> %ld (self %ld)\n", tid, thread_self());
  unsigned char *ts = calloc(1, 904);
  unsigned long *gpr = (unsigned long *)ts;
  char *stk = malloc(1<<16);
  void **desc = (void **)fn;
  unsigned long toc; __asm__("mr %0,2":"=r"(toc));
  gpr[1] = ((unsigned long)stk + (1<<16) - 256) & ~15UL;
  gpr[2] = (unsigned long)desc[1];
  gpr[3] = 1234;
  *(unsigned long *)(ts+264) = (unsigned long)desc[0];  /* iar */
  *(int ***)(ts+576) = (int **)0;
  int r = thread_setstate(tid, ts, 0);
  printf("thread_setstate -> %d\n", r);
  for (long i=0;i<200000000 && !flag;i++);
  printf("flag=%d arg=%ld tid=%ld\n", flag, seen_arg, seen_tid);
  return 0;
}
