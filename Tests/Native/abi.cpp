#include "Utility/thread_compat.h"
#include "Utility/time_compat.h"
#include "bittype.h"
#include <atomic>
#include <thread>
#include <chrono>
#include <cstdio>
static_assert(sizeof(uint32) == 4 && sizeof(sint32) == 4, "file integer widths");
static_assert(sizeof(DWORD) == 4 && sizeof(ULONG) == 4, "Windows integer widths");
int main()
{
    const int mainId = GetCurrentThreadId();
    std::atomic<int> childId{0};
    std::thread child([&] { childId = GetCurrentThreadId(); });
    child.join();
    if (mainId <= 0 || childId <= 0 || mainId == childId) return 1;
    const auto start = std::chrono::steady_clock::now();
    const unsigned tick = GetTickCount();
    Sleep(20);
    if (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(20)) return 2;
    if (GetTickCount() - tick < 19) return 3;
    std::puts("native thread identity, sleep, clock and ABI checks passed");
}
