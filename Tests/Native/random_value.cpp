// Production RandomValue.cpp against the Windows reference:
// Reference/random_windows.txt is the output of the original EA generator
// (Reference/random_capture.cpp, i686 MinGW with the game's x87 mode, under
// Wine) over the inputs in Reference/random_inputs.h. Lockstep simulation needs
// the logic stream bit-identical on every platform and word size: this prints
// the same report from the production code, in the native simulation FP mode,
// and compares it line by line; on a 64-bit host that shows the generator has no
// long or pointer-sized arithmetic.
//
//   native_random_value_test REFERENCE.txt
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"
#include "Reference/random_inputs.h"

#include "Common/AudioRandomValue.h"
#include "Common/RandomValue.h"
#include "Common/SimulationFloatingPoint.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

using namespace random_inputs;

namespace {

std::vector<std::string> s_report;
std::string s_line;

void append(const char *format, ...)
{
	char text[128];
	va_list args;
	va_start(args, format);
	std::vsnprintf(text, sizeof(text), format, args);
	va_end(args);
	s_line += text;
}

void endLine()
{
	s_report.push_back(s_line);
	s_line.clear();
}

unsigned bits(Real value)
{
	unsigned out;
	std::memcpy(&out, &value, sizeof(out));
	return out;
}

typedef Int (*IntDraw)(int, int, const char *, int);
typedef Real (*RealDraw)(Real, Real, const char *, int);

template <size_t N>
void ints(const char *stream, IntDraw draw, const IntSpan (&ranges)[N])
{
	for (const IntSpan &range : ranges)
	{
		append("%s int %d %d", stream, range.lo, range.hi);
		for (unsigned i = 0; i < kDrawsPerRange; ++i)
			append(" %d", draw(range.lo, range.hi, __FILE__, __LINE__));
		endLine();
	}
}

template <size_t N>
void reals(const char *stream, RealDraw draw, const RealSpan (&ranges)[N])
{
	for (const RealSpan &range : ranges)
	{
		append("%s real %08X %08X", stream, bits(range.lo), bits(range.hi));
		for (unsigned i = 0; i < kDrawsPerRange; ++i)
			append(" %08X", bits(draw(range.lo, range.hi, __FILE__, __LINE__)));
		endLine();
	}
}

} // namespace

int main(int argc, char **argv)
{
	if (argc != 2)
	{
		std::fprintf(stderr, "usage: %s REFERENCE.txt\n", argv[0]);
		return 2;
	}
	if (!resetSimulationFloatingPoint())
	{
		std::fprintf(stderr, "cannot set the simulation floating-point mode\n");
		return 1;
	}

	for (unsigned seed : kSeeds)
	{
		InitRandom(seed);
		append("seed %08X base %08X crc %08X", seed, GetGameLogicRandomSeed(), GetGameLogicRandomSeedCRC());
		endLine();
		ints("logic", GetGameLogicRandomValue, kLogicIntRanges);
		reals("logic", GetGameLogicRandomValueReal, kLogicRealRanges);
		ints("client", GetGameClientRandomValue, kClientIntRanges);
		reals("client", GetGameClientRandomValueReal, kClientRealRanges);
		ints("audio", GetGameAudioRandomValue, kClientIntRanges);
		reals("audio", GetGameAudioRandomValueReal, kClientRealRanges);
		unsigned fold = 0;
		for (unsigned i = 0; i < kLongRun; ++i)
			fold = fold * 31u + unsigned(GetGameLogicRandomValue(0, 0x7FFFFFFE, __FILE__, __LINE__));
		append("logic run %u %08X crc %08X", kLongRun, fold, GetGameLogicRandomSeedCRC());
		endLine();
	}

	std::ifstream in(argv[1]);
	std::vector<std::string> reference;
	for (std::string line; std::getline(in, line);)
	{
		// The scale factor is file static in production (1.0f / UINT_MAX, the
		// original's 1 / (2^32 - 1) rounded to float: both 2^-32); every Real
		// draw below depends on it.
		if (line.compare(0, 11, "multfactor ") != 0 && line.compare(0, 1, "#") != 0) // and the provenance header
			reference.push_back(line);
	}
	bool ok = !reference.empty() && reference.size() == s_report.size();
	for (size_t i = 0; i < s_report.size(); ++i)
	{
		const char *expected = i < reference.size() ? reference[i].c_str() : "(missing)";
		if (s_report[i] != expected)
		{
			std::fprintf(stderr, "mismatch: native '%s'\n       Windows reference '%s'\n", s_report[i].c_str(), expected);
			ok = false;
		}
	}

	std::printf("%zu lines compared with %s: %s\n", s_report.size(), argv[1], ok ? "match" : "MISMATCH");
	return ok ? 0 : 1;
}
