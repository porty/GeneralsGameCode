#include "thread.h"
#include <csignal>
#include <cstdlib>
#include <thread>
#include <sys/wait.h>
#include <unistd.h>

class TestThread : public ThreadClass {
    void Thread_Function() override {}
};

int main()
{
    const unsigned main_id = ThreadClass::_Get_Current_Thread_ID();
    unsigned child_id = 0;
    std::thread child([&] { child_id = ThreadClass::_Get_Current_Thread_ID(); });
    child.join();
    if (!main_id || !child_id || main_id == child_id) return 1;
    { TestThread t; t.Set_Priority(0); t.Stop(); }
    ThreadClass::Switch_Thread();
    pid_t pid = fork();
    if (pid < 0) return 2;
    if (pid == 0) { TestThread t; t.Execute(); _exit(0); }
    int status = 0;
    if (waitpid(pid, &status, 0) != pid || !WIFSIGNALED(status) || WTERMSIG(status) != SIGABRT) return 3;
    return 0;
}
