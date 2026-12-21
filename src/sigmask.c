/* sigmask: on macOS, does another thread's sigprocmask() or longjmp() change this thread's
 * signal mask? A thread blocks SIGUSR1, then the main thread calls each in turn.
 *
 * Build: cc -o sigmask sigmask.c   (native), or cc -arch x86_64 -o sigmask sigmask.c (Rosetta)
 * On macOS 27.3, natively and under Rosetta: "NO" after sigprocmask and after setjmp/longjmp,
 * "yes" after _setjmp/_longjmp.
 */
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <unistd.h>
static volatile int phase;
static void *a(void *x){ sigset_t s,c; sigemptyset(&s); sigaddset(&s,SIGUSR1);
  pthread_sigmask(SIG_BLOCK,&s,NULL); phase=1; while(phase<2) usleep(1000);
  pthread_sigmask(SIG_BLOCK,NULL,&c); printf("  thread A: SIGUSR1 still blocked after other thread's %s: %s\n",(char*)x,sigismember(&c,SIGUSR1)?"yes":"NO"); return 0;}
int main(){ pthread_t t; jmp_buf j; sigset_t e; sigemptyset(&e);
  /* test 1: plain sigprocmask on another thread */
  pthread_create(&t,0,a,"sigprocmask"); while(phase<1) usleep(1000);
  sigprocmask(SIG_SETMASK,&e,NULL); phase=2; pthread_join(t,0);
  /* test 2: setjmp/longjmp on another thread */
  phase=0; pthread_create(&t,0,a,"setjmp/longjmp"); while(phase<1) usleep(1000);
  if(!setjmp(j)) longjmp(j,1); phase=2; pthread_join(t,0);
  /* test 3: _setjmp/_longjmp */
  phase=0; pthread_create(&t,0,a,"_setjmp/_longjmp"); while(phase<1) usleep(1000);
  if(!_setjmp(j)) _longjmp(j,1); phase=2; pthread_join(t,0);
  return 0; }
