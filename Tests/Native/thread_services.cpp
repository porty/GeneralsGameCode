#include "thread.h"
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
// Released by the test; a detached worker reads only these globals after Stop.
static std::atomic<bool> g_release{false};
static std::atomic<int> g_detachedExited{0};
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
        if (stubborn) {
            while (!g_release.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            ++g_detachedExited;
            return;
        }
        while (running.load()) Switch_Thread();
    }
};
// Keeps testing the running flag after its owner timed out in Stop and deleted
// it. The flag lives in the shared control block, so these reads must not touch
// the freed object (ASan reports a heap-use-after-free if they do).
static std::atomic<bool> g_spinRelease{false};
static std::atomic<int> g_spinReadsAfterStop{0};
static std::atomic<bool> g_spinSawRunning{false};
static std::atomic<bool> g_spinExited{false};
class SpinOnRunning : public ThreadClass {
public:
    std::promise<void> entered;
    ~SpinOnRunning() { Stop(); }
    void Thread_Function() override {
        entered.set_value(); // last use of this object's own state
        while (!g_spinRelease.load()) {
            if (running) g_spinSawRunning = true;
            else ++g_spinReadsAfterStop;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        while (running) Switch_Thread(); // the production loop shape; already false
        g_spinExited = true;
    }
};
// Touches no member state: Execute's start handshake must keep the base class
// from using a deleted object however quickly Stop and delete follow.
class QuickSpin : public ThreadClass {
public:
    ~QuickSpin() { Stop(); }
    void Thread_Function() override { while (running) Switch_Thread(); }
};
class QuickReturn : public ThreadClass {
public:
    ~QuickReturn() { Stop(); }
    void Thread_Function() override {}
};
// Writes its own members before and while testing running: with Stop(0) right
// after Execute the owner deletes the object while the worker may still be here,
// so the object's memory must be held until the worker returns (ASan reports a
// heap-use-after-free otherwise, and a vptr loaded after the derived destructor
// ran would call the pure virtual).
// (Writes go through a pointer taken on entry: member access through a
// destroyed derived object is the documented user-code hazard, and UBSan's vptr
// check reports it, whereas this test checks that the memory stays allocated.)
class TouchesMembers : public ThreadClass {
public:
    ~TouchesMembers() { Stop(0); }
    void Thread_Function() override {
        volatile unsigned* id = &ThreadID;
        *id = *id + 1;
        while (running) { *id = *id + 1; Switch_Thread(); }
        *id = *id + 1;
    }
};
// Ignores running until released and keeps writing its members and reading the
// base class's name meanwhile: deleted after a timed-out Stop, it must find its
// memory still allocated.
static std::atomic<bool> g_heldRelease{false};
static std::atomic<bool> g_heldInside{false};
static std::atomic<int> g_heldWritesAfterDelete{0};
static std::atomic<bool> g_heldDeleted{false};
class KeepsWriting : public ThreadClass {
public:
    KeepsWriting() : ThreadClass("keeps writing") {}
    void Thread_Function() override {
        volatile unsigned* id = &ThreadID;
        const volatile char* name = ThreadName;
        g_heldInside = true;
        while (!g_heldRelease.load()) {
            *id = *id + 1;
            if (name[0] != 'k') std::abort();
            if (g_heldDeleted.load()) ++g_heldWritesAfterDelete;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        *id = *id + 1;
    }
};
static bool WaitForNoHeldObjects() {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (ThreadClass::Native_Held_Objects() != 0 && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return ThreadClass::Native_Held_Objects() == 0;
}
int main() {
    { TestThread t; t.Stop(); }
    // Execute; Stop(0); delete: the deadline is shorter than any scheduling delay,
    // so the worker is anywhere between the start handshake and the end of its
    // Thread_Function when the object is destroyed.
    for (int i = 0; i < 300; ++i) {
        ThreadClass* q;
        switch (i % 3) {
        case 0: q = new QuickReturn; break;
        case 1: q = new QuickSpin; break;
        default: q = new TouchesMembers; break;
        }
        q->Execute();
        q->Stop(0);
        delete q;
    }
    if (!WaitForNoHeldObjects()) return 11;
    // Stop(timeout); delete while the worker is inside Thread_Function and keeps
    // using the object: the memory is held, then freed by the worker.
    {
        KeepsWriting* writer = new KeepsWriting;
        writer->Execute();
        while (!g_heldInside.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        writer->Stop(10); // times out
        delete writer;
        if (ThreadClass::Native_Held_Objects() != 1) return 12;
        g_heldDeleted = true;
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (g_heldWritesAfterDelete.load() < 10 && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if (g_heldWritesAfterDelete.load() < 10) return 13;
        g_heldRelease = true;
        if (!WaitForNoHeldObjects()) return 14;
    }
    // Execute; Stop(10); delete, with workers that loop on running or return at once.
    for (int i = 0; i < 300; ++i) {
        ThreadClass* q = i % 2 ? static_cast<ThreadClass*>(new QuickReturn) : new QuickSpin;
        q->Execute();
        q->Stop(10);
        delete q;
    }
    {
        SpinOnRunning* spinner = new SpinOnRunning;
        auto ready = spinner->entered.get_future();
        spinner->Execute(); ready.get();
        while (!g_spinSawRunning.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        spinner->Stop(10); // times out: the worker ignores the request for now
        delete spinner;
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (g_spinReadsAfterStop.load() < 20 && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        g_spinRelease = true;
        while (!g_spinExited.load() && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if (g_spinReadsAfterStop.load() < 20 || !g_spinExited.load()) return 10;
        std::this_thread::sleep_for(std::chrono::milliseconds(50)); // let the epilogue run
    }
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
    // Timed-out Stop detaches (Windows force-kills), returns promptly, reports
    // not running, permits restart and destruction; the worker's epilogue must
    // not touch the destroyed object (ASan checks this).
    {
        TestThread* stuck = new TestThread; stuck->stubborn = true;
        auto ready = stuck->entered.get_future();
        stuck->Execute(); ready.get();
        auto t0 = std::chrono::steady_clock::now();
        stuck->Stop(10);
        auto waited = std::chrono::steady_clock::now() - t0;
        if (stuck->Is_Running() || waited > std::chrono::seconds(2)) return 6;
        stuck->entered = std::promise<unsigned>();
        auto again = stuck->entered.get_future();
        stuck->Execute(); again.get();
        stuck->Stop(10);
        delete stuck;
        g_release = true;
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (g_detachedExited.load() < 2 && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if (g_detachedExited.load() != 2) return 7;
        std::this_thread::sleep_for(std::chrono::milliseconds(50)); // let epilogues run
    }
    // Switch_Thread sleeps (about 1 ms) rather than yielding a spinning core.
    {
        auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 20; ++i) ThreadClass::Switch_Thread();
        if (std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(15)) return 8;
    }
    // A lowered priority (the texture loader's -4, which DX8Wrapper's device
    // creation requests) is accepted as a hint natively, before and after
    // Execute; the worker runs as usual.
    {
        TestThread low;
        low.Set_Priority(-4);
        auto ready = low.entered.get_future();
        low.Execute();
        low.Set_Priority(-4);
        if (!ready.get() || !low.Is_Running()) return 15;
        low.Stop();
    }
    // A raised priority is a hint natively too: stored, not applied, said
    // once on stderr (it aborted until batch 35b); the worker runs as usual.
    {
        int err[2];
        if (pipe(err) != 0) return 16;
        pid_t raise = fork();
        if (raise < 0) return 16;
        if (!raise) {
            dup2(err[1], 2);
            close(err[0]);
            TestThread high;
            high.Set_Priority(1);
            auto ready = high.entered.get_future();
            high.Execute();
            high.Set_Priority(2);
            if (!ready.get() || !high.Is_Running()) _exit(1);
            high.Stop();
            _exit(0);
        }
        close(err[1]);
        std::string said;
        char b[256];
        for (ssize_t n; (n = read(err[0], b, sizeof(b))) > 0;) said.append(b, size_t(n));
        close(err[0]);
        int raised;
        if (waitpid(raise, &raised, 0) != raise || !WIFEXITED(raised) || WEXITSTATUS(raised) != 0) return 17;
        const std::string line = "ThreadClass: native thread priorities are hints; a raised priority is ignored\n";
        const size_t first = said.find(line);
        if (first == std::string::npos || said.find(line, first + 1) != std::string::npos) return 18;
    }
    // Self-stop remains a lifecycle violation and aborts.
    pid_t pid=fork();
    if(pid<0) return 3;
    if(!pid) {
        TestThread bad; bad.self=true;
        auto ready=bad.entered.get_future();
        bad.Execute(); ready.get(); bad.Stop(10); _exit(0);
    }
    int status;
    if(waitpid(pid,&status,0)!=pid || !WIFSIGNALED(status) || WTERMSIG(status)!=SIGABRT) return 4;
    return 0;
}
