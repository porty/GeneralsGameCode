// native_vc6_sort: Lib/VC6Sort.h leaves elements that compare equal in the
// order the VC6 build's std::sort (STLport 4.5.3) leaves them in, whatever
// this platform's C++ library does (batch 53c). 6005 inputs of up to 32000
// pairs of an ID and a size, sorted by size, largest first, as PartitionSolver
// does; one hash of every resulting order. Among them the ones that defeat a
// median of three, so that the sort falls back on its heapsort.
//
// The reference is this file: built with VC6 against STLport it prints its own
// std::sort's hash (the port is left out there), under Wine:
//   cl /nologo /GX /O2 /MD /I<stlport-src>/stlport vc6_sort.cpp && wine vc6_sort.exe
// libstdc++ 16 prints 4a205f5c and libc++ 20 and 22 10352540 for theirs.
#include <algorithm>
#include <vector>
#include <utility>
#include <stdio.h>

typedef std::pair<unsigned int, unsigned int> Entry;
static bool greater_than(Entry a, Entry b) { return a.second > b.second; }

#if !defined(_MSC_VER) || _MSC_VER >= 1300
#define HAVE_PORT 1
#include "Lib/VC6Sort.h"
#endif

static unsigned int seed = 1;
static unsigned int rnd() { seed = seed * 1664525u + 1013904223u; return seed >> 8; }

struct Hash
{
	unsigned int h;
	Hash() : h(2166136261u) {}
	void add(const std::vector<Entry> &v)
	{
		for (size_t i = 0; i < v.size(); ++i)
		{
			unsigned int id = v[i].first;
			for (int b = 0; b < 4; ++b, id >>= 8)
				h = (h ^ (id & 0xff)) * 16777619u;
		}
		h = (h ^ 0xff) * 16777619u;
	}
};

static void fill(std::vector<Entry> &v, int n, int pattern, int sizes)
{
	int i;
	v.clear();
	for (i = 0; i < n; ++i)
	{
		unsigned int size;
		switch (pattern)
		{
		case 0: size = 1 + rnd() % sizes; break;							// random, few sizes
		case 1: size = 1; break;											// all equal
		case 2: size = 1 + (unsigned int)i * sizes / (n ? n : 1); break;	// rising runs
		case 3: size = 1 + (unsigned int)(n - i) * sizes / (n ? n : 1); break;	// falling runs
		case 4: size = (i < n / 2) ? (unsigned int)i : (unsigned int)(n - i); break;	// organ pipe, all different in each half
		case 5: size = (i % 2) ? (unsigned int)(n / 2 + i) : (unsigned int)i; break;	// interleaved (hard for a median of three)
		default: size = rnd(); break;										// all different
		}
		v.push_back(std::make_pair((unsigned int)i, size));
	}
}

int main()
{
	Hash library, port;
	int cases = 0, differ = 0;
	std::vector<Entry> v, w;
	for (int round = 0; round < 6000; ++round)
	{
		seed = 5300u + (unsigned int)round;
		const int n = (round % 50 == 49) ? 2000 + (int)(rnd() % 6000) : (int)(rnd() % 300);
		fill(v, n, round % 7, 1 + (int)(rnd() % 6));
		w = v;
		std::sort(v.begin(), v.end(), greater_than);
		library.add(v);
#ifdef HAVE_PORT
		if (!w.empty())
			rts_vc6_stl::sort(&w[0], &w[0] + w.size(), greater_than);
		port.add(w);
		differ += v != w;
#endif
		++cases;
	}
	// The classic input that defeats a median of three (Musser), to reach the depth limit and its heapsort.
	for (int k = 1000; k <= 16000; k *= 2)
	{
		int i; // (one declaration: VC6 keeps a for statement's variable alive after it)
		size_t j;
		v.clear();
		for (i = 0; i < k; ++i)
			v.push_back(std::make_pair((unsigned int)i, (unsigned int)((i % 2 == 0) ? i + 1 : k + i + (k % 2 == 0 ? 0 : 1))));
		for (i = 0; i < k; ++i)
			v.push_back(std::make_pair((unsigned int)(k + i), (unsigned int)(2 * (i + 1))));
		for (j = 0; j < v.size(); ++j)
			v[j].second = 1000000u - v[j].second / 3; // (rising for greater_than, with ties of three)
		w = v;
		std::sort(v.begin(), v.end(), greater_than);
		library.add(v);
#ifdef HAVE_PORT
		rts_vc6_stl::sort(&w[0], &w[0] + w.size(), greater_than);
		port.add(w);
		differ += v != w;
#endif
		++cases;
	}
	printf("%d inputs\nthis library's std::sort   %08x\n", cases, library.h);
#ifdef HAVE_PORT
	const unsigned int VC6Hash = 0x72e14d3cu; // the line above, printed by the VC6 build
	printf("rts_vc6_stl::sort          %08x   (%d input(s) not in this library's order)\n", port.h, differ);
	if (port.h != VC6Hash)
	{
		printf("vc6_sort: FAIL: VC6's std::sort gives %08x\n", VC6Hash);
		return 1;
	}
	printf("vc6_sort: PASS\n");
#endif
	return 0;
}
