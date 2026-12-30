// review53b: the order std::sort gives PartitionSolver's elements (pairs of an ID and a size, sorted by size,
// largest first, with a comparator that calls equal sizes equal). Prints, for a fixed list of inputs, the IDs in
// the order the library leaves them; one line per input, so that the outputs of libstdc++, libc++ and VC6's
// STLport can be compared with diff. Plain C++98 (VC6 compiles it).
//   sort_ties            every input
//   sort_ties summary    per input: whether the order is the stable one
#include <algorithm>
#include <vector>
#include <utility>
#include <stdio.h>
#include <string.h>

typedef std::pair<unsigned int, unsigned int> Entry; // (PairObjectIDAndUInt: ObjectID, UnsignedInt)

static bool greater_than(Entry a, Entry b)
{
	return a.second > b.second;
}

static unsigned int seed = 1;
static unsigned int rnd() { seed = seed * 1664525u + 1013904223u; return seed >> 8; }

static bool stableOrder(const std::vector<Entry> &v)
{
	for (size_t i = 1; i < v.size(); ++i)
		if (v[i - 1].second == v[i].second && v[i - 1].first > v[i].first)
			return false;
	return true;
}

static void run(const char *what, int n, int kind, bool summary)
{
	std::vector<Entry> v;
	int i;
	for (i = 0; i < n; ++i)
	{
		unsigned int size = 1;
		switch (kind)
		{
		case 0: size = 1; break;									// all infantry
		case 1: size = (i % 5 == 4) ? 3 : 1; break;					// a vehicle after every four
		case 2: size = 1 + rnd() % 3; break;						// sizes 1 to 3
		case 3: size = (i < n / 2) ? 1 : 3; break;					// the small ones first
		case 4: size = (i == n - 1) ? 0x7fffff : 1; break;			// one that fits nowhere, last
		case 5: size = 8; break;									// transports of one kind (Chinooks)
		case 6: size = (i & 1) ? 8 : 5; break;						// two kinds, by turns
		}
		v.push_back(std::make_pair((unsigned int)(100 + i), size));
	}
	std::sort(v.begin(), v.end(), greater_than);
	if (summary)
	{
		printf("%-28s n=%-3d %s\n", what, n, stableOrder(v) ? "stable" : "NOT the stable order");
		return;
	}
	printf("%s n=%d:", what, n);
	for (i = 0; i < n; ++i)
		printf(" %u", v[i].first);
	printf("\n");
}

int main(int argc, char **argv)
{
	static const char *const kinds[7] = { "all-size-1", "every-fifth-3", "random-1-3", "small-first", "one-huge-last", "transports-8", "transports-5-8" };
	static const int counts[] = { 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 15, 16, 17, 20, 24, 25, 30, 31, 32, 33, 40, 50, 64, 100, 129, 200 };
	const bool summary = argc > 1 && !strcmp(argv[1], "summary");
	int k;
	size_t c;
	for (k = 0; k < 7; ++k)
		for (c = 0; c < sizeof(counts) / sizeof(counts[0]); ++c)
		{
			seed = 53u + (unsigned int)k * 1000u + (unsigned int)counts[c];
			run(kinds[k], counts[c], k, summary);
		}
	return 0;
}
