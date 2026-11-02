#include "thread.h"
#include <csignal>
#include <cstdlib>
#include <sys/wait.h>
#include <unistd.h>
class TestThread : public ThreadClass {
public:
    std::promise<unsigned> entered;
    bool natural = false;
    bool self = false;
    bool stubborn = false;
    ~TestThread() { Stop(); }
    void Thread_Function() override {
        entered.set_value(_Get_Current_Thread_ID());
        if (self) Stop();
        if (natural) return;
        while (stubborn || running.load()) std::this_thread::yield();
    }
};
int main() {
    { TestThread t; t.Stop(); }
    for (int i=0;i<50;++i) {
        TestThread t;
        auto ready=t.entered.get_future();
        t.Execute();
        t.Stop();
        if (!ready.get()) return 1;
    }
    { TestThread live; auto ready=live.entered.get_future(); live.Execute();
      if (!ready.get() || !live.Is_Running()) return 5; live.Stop(); }
    TestThread t; t.natural=true;
    for (int i=0;i<20;++i) {
        t.entered=std::promise<unsigned>();
        auto ready=t.entered.get_future();
        t.Execute();
        if (!ready.get()) return 2;
        while(t.Is_Running()) std::this_thread::yield();
    }
    t.Stop();
    for(int mode=0;mode<2;++mode) {
        pid_t pid=fork();
        if(pid<0) return 3;
        if(!pid) {
            TestThread bad; bad.self=mode; bad.stubborn=!mode;
            auto ready=bad.entered.get_future();
            bad.Execute(); ready.get(); bad.Stop(10); _exit(0);
        }
        int status;
        if(waitpid(pid,&status,0)!=pid || !WIFSIGNALED(status) || WTERMSIG(status)!=SIGABRT) return 4;
    }
    return 0;
}
