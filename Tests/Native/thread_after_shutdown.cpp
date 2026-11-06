// A ThreadClass worker detached by a timed-out Stop that returns only after the
// engine's memory manager has shut down (shutdownMemoryManager), with the real
// GameMemory.cpp replacing the global operator new and delete, as in the game.
// The deferred free of the object's memory and the worker's own bookkeeping
// must not go through the engine allocator then: it is gone (a null
// TheDynamicMemoryAllocator) and its blocks were returned to the system.
#include "Utility/compat.h"
#include "Precompiled/precompiled.h"
#include "Precompiled/BaseTypes.h"
#include "Common/GameMemory.h"
#include "Common/CriticalSection.h"
#include "thread.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "check failed: %s (line %d)\n", #x, __LINE__); std::abort(); } } while (0)
CriticalSection poolLock, dmaLock;
CriticalSection *TheMemoryPoolCriticalSection = &poolLock;
CriticalSection *TheDmaCriticalSection = &dmaLock;
void userMemoryAdjustPoolSize(const char *, Int&, Int&) {}
void userMemoryManagerGetDmaParms(Int *count, const PoolInitRec **params)
{ *count = 0; *params = nullptr; }
void userMemoryManagerInitPools() {}

static std::atomic<bool> g_inside{false};
static std::atomic<bool> g_release{false};
static std::atomic<int> g_writesAfterShutdown{0};
static std::atomic<bool> g_shutDown{false};
static std::atomic<bool> g_returned{false};

// Ignores running until released, writing its own memory meanwhile.
class OutlivesShutdown : public ThreadClass {
public:
    OutlivesShutdown() : ThreadClass("outlives shutdown") {}
    void Thread_Function() override {
        volatile unsigned* id = &ThreadID;
        g_inside = true;
        while (!g_release.load()) {
            *id = *id + 1;
            if (g_shutDown.load()) ++g_writesAfterShutdown;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        *id = *id + 1;
        g_returned = true;
    }
};

int main() {
    initMemoryManager();
    CHECK(isMemoryManagerOfficiallyInited());
    CHECK(TheDynamicMemoryAllocator != nullptr);
    // The engine's operator new is in place (a plain allocation goes to it).
    int* probe = new int(7);
    CHECK(*probe == 7);
    delete probe;

    OutlivesShutdown* worker = NEW OutlivesShutdown;
    worker->Execute();
    while (!g_inside.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    worker->Stop(10); // times out: the worker is detached
    delete worker;    // memory held for the worker
    CHECK(ThreadClass::Native_Held_Objects() == 1);

    shutdownMemoryManager();
    // Not skipped: nothing was allocated before main, so this is the real shutdown.
    CHECK(TheDynamicMemoryAllocator == nullptr);
    g_shutDown = true;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (g_writesAfterShutdown.load() < 10 && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CHECK(g_writesAfterShutdown.load() >= 10);

    // The worker returns now, frees the object's memory and its control blocks.
    g_release = true;
    while ((!g_returned.load() || ThreadClass::Native_Held_Objects() != 0)
           && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CHECK(g_returned.load());
    CHECK(ThreadClass::Native_Held_Objects() == 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(50)); // let the epilogue finish
    std::printf("thread_after_shutdown: passed\n");
    return 0;
}
