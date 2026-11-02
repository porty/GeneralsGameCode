#include "Utility/compat.h"
#include "Precompiled/precompiled.h"
#include "Precompiled/BaseTypes.h"
#include "Common/GameMemory.h"
#include "Common/CriticalSection.h"
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <climits>
#include <initializer_list>
#include "Common/GameMemorySize.h"
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "check failed: %s:%d: %s\n", __FILE__, __LINE__, #x); std::abort(); } } while (0)
#include <new>
CriticalSection poolLock, dmaLock;
CriticalSection *TheMemoryPoolCriticalSection = &poolLock;
CriticalSection *TheDmaCriticalSection = &dmaLock;
// Standalone configuration callback: retain the requested pool counts.
void userMemoryAdjustPoolSize(const char *, Int&, Int&) {}
int main()
{
    for (int attempt = 0; attempt < 16; ++attempt) {
        MemoryPool pool;
        pool.init(nullptr, "failed growth", 32, 4, INT_MAX - 3);
        void *blocks[4];
        for (auto &p : blocks) p = pool.allocateBlockImplementation();
        bool rejected = false;
        try { pool.allocateBlockImplementation(); }
        catch (ErrorCode error) { CHECK(error == ERROR_OUT_OF_MEMORY); rejected = true; }
        CHECK(rejected);
        CHECK(pool.getUsedBlockCount() == 4);
        for (auto p : blocks) pool.freeBlock(p);
        void *recovered = pool.allocateBlockImplementation();
        pool.freeBlock(recovered);
    }
    CHECK(GameMemorySize::fromSize(INT_MAX) == INT_MAX);
    CHECK(GameMemorySize::productFromSize(0, static_cast<size_t>(-1)) == 0);
    for (size_t size : {static_cast<size_t>(INT_MAX) + 1, static_cast<size_t>(-1)}) {
        bool rejected = false;
        try { GameMemorySize::fromSize(size); }
        catch (ErrorCode error) { CHECK(error == ERROR_OUT_OF_MEMORY); rejected = true; }
        CHECK(rejected);
        rejected = false;
        try { GameMemorySize::productFromSize(size, size); }
        catch (ErrorCode error) { CHECK(error == ERROR_OUT_OF_MEMORY); rejected = true; }
        CHECK(rejected);
    }
    MemoryPoolFactory factory;
    factory.init();
    DynamicMemoryAllocator *dma = factory.createDynamicMemoryAllocator(0, nullptr);
    const int sizes[] = {0, 1, 16, 17, 32, 33, 64, 65, 128, 129, 256, 257, 512, 513, 1024, 1025, 4097};
    for (int pass = 0; pass < 3; ++pass) {
        void *blocks[sizeof(sizes)/sizeof(sizes[0])];
        for (unsigned i = 0; i < sizeof(sizes)/sizeof(sizes[0]); ++i) {
            blocks[i] = dma->allocateBytes(sizes[i], "lifecycle");
            CHECK(reinterpret_cast<uintptr_t>(blocks[i]) % alignof(std::max_align_t) == 0);
            for (int j = 0; j < sizes[i]; ++j) CHECK(static_cast<unsigned char *>(blocks[i])[j] == 0);
            std::memset(blocks[i], 0xa5, sizes[i]);
        }
        for (auto block : blocks) dma->freeBytes(block);
    }
    for (int invalid : {-1, INT_MAX}) {
        bool rejected = false;
        try { dma->allocateBytes(invalid, "invalid"); } catch (...) { rejected = true; }
        CHECK(rejected);
    }
    dma->freeBytes(nullptr);
    factory.destroyDynamicMemoryAllocator(dma);
    CHECK(GameMemorySize::add(INT_MAX, 0) == INT_MAX);
    bool overflow = false;
    try { GameMemorySize::multiply(INT_MAX, 2); } catch (...) { overflow = true; }
    CHECK(overflow);
    for (int size = 1; size < 100; ++size) {
        MemoryPool pool;
        pool.init(nullptr, "alignment", size, 4, 4);
        void *blocks[20];
        for (int pass = 0; pass < 2; ++pass) {
            for (auto &p : blocks) {
                p = pool.allocateBlockImplementation();
                CHECK(reinterpret_cast<uintptr_t>(p) % alignof(std::max_align_t) == 0);
                if (pool.getAllocationSize() >= sizeof(std::max_align_t))
                    new (p) std::max_align_t{};
            }
            CHECK(pool.getUsedBlockCount() == 20);
            for (auto p : blocks) pool.freeBlock(p);
            CHECK(pool.getUsedBlockCount() == 0);
        }
    }
}
