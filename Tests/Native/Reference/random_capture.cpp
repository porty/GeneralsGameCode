// Windows reference capture for RandomValue: the original EA generator, seeding,
// Int/Real draws for the logic, client and audio streams and the seed CRC
// (CRC::computeCRC's C++ form; release builds used equivalent inline asm),
// extracted verbatim by extract_original.py. Built with i686 MinGW (C++98,
// 32-bit) and run under Wine by reference.sh, with the x87 control word the
// game's setFPMode sets (24-bit precision, round to nearest). Its output is
// random_windows.txt, which native_random_value compares with production.
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

typedef int Int;
typedef unsigned int UnsignedInt;
typedef unsigned char UnsignedByte;
typedef float Real;
#define DEBUG_ASSERTCRASH(c, m) ((void)0)
#define DEBUG_LOG(m) ((void)0)

class CRC
{
public:
	CRC() { crc = 0; }
	void computeCRC(const void *buf, Int len);
	UnsignedInt get(void);
private:
	void addCRC(UnsignedByte val);
	UnsignedInt crc;
};

#include "original_random.inc"
#include "random_inputs.h"

using namespace random_inputs;

static char kFile[] = "capture";

static unsigned bits(Real value)
{
	unsigned out;
	memcpy(&out, &value, sizeof(out));
	return out;
}

typedef Int (*IntDraw)(int, int, char *, int);
typedef Real (*RealDraw)(Real, Real, char *, int);

static void ints(const char *stream, IntDraw draw, const IntSpan *ranges, unsigned count)
{
	for (unsigned r = 0; r < count; ++r)
	{
		printf("%s int %d %d", stream, ranges[r].lo, ranges[r].hi);
		for (unsigned i = 0; i < kDrawsPerRange; ++i)
			printf(" %d", draw(ranges[r].lo, ranges[r].hi, kFile, 0));
		printf("\n");
	}
}

static void reals(const char *stream, RealDraw draw, const RealSpan *ranges, unsigned count)
{
	for (unsigned r = 0; r < count; ++r)
	{
		printf("%s real %08X %08X", stream, bits(ranges[r].lo), bits(ranges[r].hi));
		for (unsigned i = 0; i < kDrawsPerRange; ++i)
			printf(" %08X", bits(draw(ranges[r].lo, ranges[r].hi, kFile, 0)));
		printf("\n");
	}
}

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

int main()
{
	// GameLogic's setFPMode (Windows): 24-bit precision, round to nearest.
	_controlfp(_PC_24 | _RC_NEAR, _MCW_PC | _MCW_RC);
	printf("multfactor %08X\n", bits(theMultFactor));
	for (unsigned s = 0; s < COUNT(kSeeds); ++s)
	{
		InitRandom(kSeeds[s]);
		printf("seed %08X base %08X crc %08X\n", kSeeds[s], GetGameLogicRandomSeed(), GetGameLogicRandomSeedCRC());
		ints("logic", GetGameLogicRandomValue, kLogicIntRanges, COUNT(kLogicIntRanges));
		reals("logic", GetGameLogicRandomValueReal, kLogicRealRanges, COUNT(kLogicRealRanges));
		ints("client", GetGameClientRandomValue, kClientIntRanges, COUNT(kClientIntRanges));
		reals("client", GetGameClientRandomValueReal, kClientRealRanges, COUNT(kClientRealRanges));
		ints("audio", GetGameAudioRandomValue, kClientIntRanges, COUNT(kClientIntRanges));
		reals("audio", GetGameAudioRandomValueReal, kClientRealRanges, COUNT(kClientRealRanges));
		unsigned fold = 0;
		for (unsigned i = 0; i < kLongRun; ++i)
			fold = fold * 31u + unsigned(GetGameLogicRandomValue(0, 0x7FFFFFFE, kFile, 0));
		printf("logic run %u %08X crc %08X\n", kLongRun, fold, GetGameLogicRandomSeedCRC());
	}
	return 0;
}
