// WWLib's ObjectPoolClass (mempool.h) natively: a block starts with the
// pointer linking it to the next block, and the objects follow that pointer.
// The Windows text placed them one uint32 after the block's start, which on a
// 64-bit target overlaps the link's upper half and misaligns every object:
// writing the block's first object corrupted the link, which the pool's
// destructor then followed (batch 35: the real renderer's scene nodes crashed
// the process at exit). Run under ASan/UBSan in the sanitizer trees.
#include "Utility/compat.h"
#include "WWLib/always.h"
#include "WWLib/mempool.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

struct PoolNode
{
	PoolNode *next;
	void *data;
	uint64_t tag;
};

int failures = 0;

void check(bool ok, const char *what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		++failures;
}

} // namespace

int main()
{
	bool aligned = true;
	{
		ObjectPoolClass<PoolNode, 4> pool;
		std::vector<PoolNode *> nodes;
		// Three blocks: each block's link is written when the next is made.
		for (int i = 0; i < 12; ++i)
		{
			PoolNode *n = pool.Allocate_Object_Memory();
			aligned = aligned && reinterpret_cast<uintptr_t>(n) % alignof(PoolNode) == 0;
			std::memset(n, 0xa5, sizeof(PoolNode));	// every byte of every object
			nodes.push_back(n);
		}
		// Distinct, non-overlapping objects.
		bool disjoint = true;
		for (size_t i = 0; i < nodes.size(); ++i)
			for (size_t j = i + 1; j < nodes.size(); ++j)
			{
				const char *a = reinterpret_cast<const char *>(nodes[i]), *b = reinterpret_cast<const char *>(nodes[j]);
				disjoint = disjoint && (a + sizeof(PoolNode) <= b || b + sizeof(PoolNode) <= a);
			}
		check(disjoint, "the pool's objects do not overlap");
		for (PoolNode *n : nodes)
			pool.Free_Object_Memory(n);
		// The destructor walks the block links written before the objects were.
	}
	check(aligned, "every object is aligned for its type");
	std::printf("%s (%d failure(s))\n", failures == 0 ? "PASS" : "FAIL", failures);
	return failures == 0 ? 0 : 1;
}
