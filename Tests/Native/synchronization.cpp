#include "mutex.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

static void check(bool ok) { if (!ok) std::abort(); }

template<class Mutex> static void exclusion()
{
    Mutex mutex;
    int count = 0;
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) threads.emplace_back([&] {
        for (int i = 0; i < 10000; ++i) {
            typename Mutex::LockClass lock(mutex);
            typename Mutex::LockClass recursive(mutex);
            ++count;
        }
    });
    for (auto& thread : threads) thread.join();
    check(count == 40000);
    // A different thread must acquire after all recursive sentries have left.
    std::thread after([&] { typename Mutex::LockClass lock(mutex); ++count; });
    after.join();
    check(count == 40001);
}

int main()
{
    exclusion<MutexClass>();
    exclusion<CriticalSectionClass>();
    MutexClass mutex;
    {
        MutexClass::LockClass held(mutex);
        check(!held.Failed());
        MutexClass::LockClass recursive(mutex, 0);
        check(!recursive.Failed());
        std::thread contender([&] {
            MutexClass::LockClass immediate(mutex, 0);
            check(immediate.Failed());
            auto start = std::chrono::steady_clock::now();
            MutexClass::LockClass timed(mutex, 40);
            check(timed.Failed());
            check(std::chrono::steady_clock::now() - start >= std::chrono::milliseconds(35));
            MutexClass independent;
            MutexClass::LockClass separate(independent, 0);
            check(!separate.Failed());
            MutexClass::LockClass invalid(mutex, -2);
            check(invalid.Failed());
        });
        contender.join();
    }
    std::thread released([&] {
        MutexClass::LockClass timed(mutex, 100);
        check(!timed.Failed());
    });
    released.join();
    std::atomic<bool> attempting{false};
    std::thread timed_waiter;
    {
        MutexClass::LockClass held(mutex);
        timed_waiter = std::thread([&] {
            attempting = true;
            MutexClass::LockClass timed(mutex, 2000);
            check(!timed.Failed());
        });
        while (!attempting) std::this_thread::yield();
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    timed_waiter.join();
    std::atomic<bool> started{false};
    std::thread waiter;
    {
        MutexClass::LockClass held(mutex);
        waiter = std::thread([&] {
            started = true;
            MutexClass::LockClass infinite(mutex, MutexClass::WAIT_INFINITE);
            check(!infinite.Failed());
        });
        while (!started) std::this_thread::yield();
    }
    waiter.join();
    std::puts("native synchronization checks passed");
}
