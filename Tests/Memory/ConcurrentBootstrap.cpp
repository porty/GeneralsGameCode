#include "Utility/compat.h"
#include "Precompiled/precompiled.h"
#include "Precompiled/BaseTypes.h"
#include "Common/GameMemory.h"
#include "Common/CriticalSection.h"
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <unistd.h>
#include <sys/wait.h>
#include <cstring>
#define CHECK(x) do { if (!(x)) std::abort(); } while (0)
CriticalSection poolLock, dmaLock;
CriticalSection *TheMemoryPoolCriticalSection = &poolLock;
CriticalSection *TheDmaCriticalSection = &dmaLock;
extern int gameMemoryFailureCountdown;
void userMemoryAdjustPoolSize(const char *, Int&, Int&) {}
static int mode, attempts, failures;
void userMemoryManagerGetDmaParms(Int *count, const PoolInitRec **params)
{
 ++attempts;
 if (mode == 1 && attempts == 1) throw ERROR_OUT_OF_MEMORY;
 if (mode == 2) { void *p = ::operator new(1); ::operator delete(p); }
 *count = 0; *params = nullptr;
}
void userMemoryManagerInitPools() {}
#include <pthread.h>
#if defined(__APPLE__)
// Darwin has no pthread barriers: one meeting of the threads.
struct pthread_barrier_t { pthread_mutex_t lock; pthread_cond_t met; int missing; };
static int pthread_barrier_init(pthread_barrier_t *b, const void *, int n) {
 b->missing = n;
 return pthread_mutex_init(&b->lock,nullptr) || pthread_cond_init(&b->met,nullptr);
}
static int pthread_barrier_wait(pthread_barrier_t *b) {
 pthread_mutex_lock(&b->lock);
 if (--b->missing == 0) pthread_cond_broadcast(&b->met);
 while (b->missing > 0) pthread_cond_wait(&b->met,&b->lock);
 return pthread_mutex_unlock(&b->lock);
}
static int pthread_barrier_destroy(pthread_barrier_t *b) {
 return pthread_cond_destroy(&b->met) || pthread_mutex_destroy(&b->lock);
}
#endif
static pthread_barrier_t barrier;
static void *worker(void *) {
 pthread_barrier_wait(&barrier);
 for (int i=0;i<1000;++i) {
  void *p;
  try { p = ::operator new(31); } catch (ErrorCode) { __sync_fetch_and_add(&failures,1); continue; }
  ::operator delete(p);
  p = STLSpecialAlloc::allocate(4099); STLSpecialAlloc::deallocate(p,4099);
 }
 return nullptr;
}
int main() {
 int descriptors[2]; CHECK(pipe(descriptors)==0);
 pid_t child = fork(); CHECK(child>=0);
 if (!child) {
  close(descriptors[0]); CHECK(dup2(descriptors[1],2)>=0);
  alarm(5); mode=2; void *p=::operator new(1); ::operator delete(p); _exit(99);
 }
 close(descriptors[1]);
 char diagnostic[256]={};
 CHECK(read(descriptors[0],diagnostic,sizeof(diagnostic)-1)>0);
 close(descriptors[0]); int status; CHECK(waitpid(child,&status,0)==child);
 CHECK(WIFSIGNALED(status) && WTERMSIG(status)==SIGABRT);
 CHECK(strstr(diagnostic,"recursive allocation during bootstrap"));
 mode=1;
 CHECK(!TheDynamicMemoryAllocator);
 CHECK(pthread_barrier_init(&barrier,nullptr,8)==0);
 pthread_t workers[8];
 for(int i=0;i<8;++i) CHECK(pthread_create(&workers[i],nullptr,worker,nullptr)==0);
 for(int i=0;i<8;++i) CHECK(pthread_join(workers[i],nullptr)==0);
 CHECK(TheDynamicMemoryAllocator);
 CHECK(attempts==2 && failures==1);
 CHECK(pthread_barrier_destroy(&barrier)==0);
}
