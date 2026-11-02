#include "Common/CriticalSection.h"
#include <thread>
#include <type_traits>
#include <vector>
#include <cassert>

static_assert(!std::is_copy_constructible<CriticalSection>::value, "mutex must not be copied");
static_assert(!std::is_copy_constructible<ScopedCriticalSection>::value, "guard must not be copied");
int main()
{
    CriticalSection mutex;
    int count = 0;
    { ScopedCriticalSection null_guard(nullptr); }
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i) threads.emplace_back([&] {
        for (int j = 0; j < 10000; ++j) {
            ScopedCriticalSection outer(&mutex);
            ScopedCriticalSection inner(&mutex);
            ++count;
        }
    });
    for (auto &thread : threads) thread.join();
    assert(count == 40000);
}
