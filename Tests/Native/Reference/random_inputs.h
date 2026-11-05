// Synthetic inputs for the RandomValue reference: compiled into the Windows
// reference capture (original EA code, i686 MinGW, C++98, x87 in the game's
// simulation mode) and into native_random_value, which runs the production
// RandomValue.cpp over the same inputs.
#ifndef RTS_RANDOM_INPUTS_H
#define RTS_RANDOM_INPUTS_H

namespace random_inputs {

// InitRandom seeds. 0x9020C49B makes seed[5] 0xFFFFFFFF, so the first draw
// carries through the whole seed array.
static const unsigned kSeeds[] = { 0u, 1u, 0x12345678u, 0x9020C49Bu, 0xFFFFFFFFu, 1700000000u };

struct IntSpan { int lo, hi; };
// Logic ranges include the edge cases the original handles by unsigned wrap:
// the full Int range (delta 0, returns hi) and lo > hi (delta wraps).
static const IntSpan kLogicIntRanges[] =
{
	{ 0, 99 }, { -50, 50 }, { 0, 0x7FFFFFFE }, { (-0x7FFFFFFF - 1), 0x7FFFFFFF },
	{ 7, 7 }, { 10, 5 }, { (-0x7FFFFFFF - 1), -1 }, { 0, 1 }, { -2, 0x7FFFFFFF },
};
// Client and audio draws changed upstream for lo >= hi: they return hi without
// drawing (the original drew once for lo == hi, and wrapped for lo > hi), which
// shifts those streams. They are not synchronized between players, so only
// ranges with lo < hi are compared with the original.
static const IntSpan kClientIntRanges[] = { { 0, 99 }, { -50, 50 }, { 0, 0x7FFFFFFE } };

struct RealSpan { float lo, hi; };
static const RealSpan kLogicRealRanges[] = { { 0.0f, 1.0f }, { -10.0f, 10.0f }, { 5.0f, 5.0f }, { 1.0f, 0.0f }, { 0.25f, 1000.5f } };
static const RealSpan kClientRealRanges[] = { { 0.0f, 1.0f }, { -10.0f, 10.0f }, { 5.0f, 5.0f }, { 0.25f, 1000.5f } };

static const unsigned kDrawsPerRange = 4;
// A long logic run, folded into one value, then the seed CRC after it.
static const unsigned kLongRun = 200000;

} // namespace random_inputs

#endif
