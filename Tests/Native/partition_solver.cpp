// native_partition_solver, _generals: the engine's PartitionSolver, which puts a
// script's units into transports, takes units (and transports) of one size in the
// order VC6's std::sort leaves them in and not in this C++ library's (batch 53c;
// native shadow partitionsolver-*). Each case gives up to 100 units of a few
// sizes and more room than they need; the solution's order and transports are
// compared with the text's own algorithm over Lib/VC6Sort.h's order and hashed
// to one committed value. Cases that std::sort would answer differently are
// counted: with none of them the test could not tell the two apart.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"
#include "Common/PartitionSolver.h"
#include "Lib/VC6Sort.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>

namespace
{
const uint32_t SolutionHash = 0x160d7c81u;
int s_failures = 0;
unsigned int s_seed = 1;

unsigned int rnd(unsigned int n) { s_seed = s_seed * 1664525u + 1013904223u; return (s_seed >> 8) % n; }
bool larger(PairObjectIDAndUInt a, PairObjectIDAndUInt b) { return a.second > b.second; }
void vc6Sort(EntriesVec &v) { rts_vc6_stl::sortAll(v, larger); }
void librarySort(EntriesVec &v) { std::sort(v.begin(), v.end(), larger); }

// PartitionSolver::solve's text (PREFER_FAST_SOLUTION) with the sort named.
SolutionVec solved(EntriesVec units, SpacesVec transports, void (*sort)(EntriesVec &))
{
	SolutionVec solution;
	sort(units);
	sort(transports);
	for (size_t i = 0; i < units.size(); ++i)
		for (size_t j = 0; j < transports.size(); ++j)
			if (units[i].second <= transports[j].second)
			{
				transports[j].second -= units[i].second;
				solution.push_back(std::make_pair(units[i].first, transports[j].first));
				break;
			}
	return solution;
}
}

int main()
{
	uint32_t hash = 2166136261u;
	int cases = 0, tellingLarge = 0, tellingSmall = 0;
	for (int round = 0; round < 1000; ++round)
	{
		s_seed = 530u + (unsigned int)round;
		const unsigned int units = 1 + rnd(round % 3 == 0 ? 16 : 100), transports = 1 + rnd(round % 4 == 0 ? 40 : 6), sizes = 1 + rnd(3);
		EntriesVec wanted;
		SpacesVec room;
		for (unsigned int i = 0; i < units; ++i)
			wanted.push_back(std::make_pair((ObjectID)(1000 + i), (UnsignedInt)(1 + rnd(sizes))));
		for (unsigned int i = 0; i < transports; ++i)
			room.push_back(std::make_pair((ObjectID)(5000 + i), (UnsignedInt)(rnd(2) ? 5 : 8)));
		PartitionSolver solver(wanted, room, PREFER_FAST_SOLUTION);
		solver.solve();
		const SolutionVec &got = solver.getSolution();
		const SolutionVec want = solved(wanted, room, vc6Sort);
		if (got != want && ++s_failures <= 10)
			std::printf("FAIL: case %d (%u units, %u transports): not VC6's assignment (%zu against %zu)\n", round, units, transports, got.size(), want.size());
		(units > 16 || transports > 16 ? tellingLarge : tellingSmall) += solved(wanted, room, librarySort) != want;
		for (const PairObjectID &p : got)
			for (uint32_t v : { (uint32_t)p.first, (uint32_t)p.second })
				for (int b = 0; b < 4; ++b, v >>= 8)
					hash = (hash ^ (v & 0xff)) * 16777619u;
		++cases;
	}
	std::printf("%d cases, hash %08x; this library's std::sort answers %d of them differently (%d of those of at most 16)\n", cases, hash, tellingLarge + tellingSmall, tellingSmall);
	if (hash != SolutionHash)
	{
		std::printf("FAIL: the committed hash is %08x\n", SolutionHash);
		++s_failures;
	}
	if (tellingLarge < 100)
	{
		std::printf("FAIL: too few cases tell VC6's order from this library's\n");
		++s_failures;
	}
	std::printf("partition_solver: %s\n", s_failures ? "FAIL" : "PASS");
	return s_failures ? 1 : 0;
}
