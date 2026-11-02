#include "Utility/compat.h"
#include "Precompiled/precompiled.h"
#include "Precompiled/BaseTypes.h"
#include "Common/GameMemory.h"
#include "Common/CriticalSection.h"
#include <cstddef>
#include <cstdint>
#include <cassert>
#include <new>
CriticalSection poolLock, dmaLock;
CriticalSection *TheMemoryPoolCriticalSection = &poolLock;
CriticalSection *TheDmaCriticalSection = &dmaLock;
int main()
{
    for (int size = 1; size < 100; ++size) {
        MemoryPool pool;
        pool.init(nullptr, "alignment", size, 4, 4);
        void *blocks[20];
        for (int pass = 0; pass < 2; ++pass) {
            for (auto &p : blocks) {
                p = pool.allocateBlockImplementation();
                assert(reinterpret_cast<uintptr_t>(p) % alignof(std::max_align_t) == 0);
                if (pool.getAllocationSize() >= sizeof(std::max_align_t))
                    new (p) std::max_align_t{};
            }
            assert(pool.getUsedBlockCount() == 20);
            for (auto p : blocks) pool.freeBlock(p);
            assert(pool.getUsedBlockCount() == 0);
        }
    }
}
