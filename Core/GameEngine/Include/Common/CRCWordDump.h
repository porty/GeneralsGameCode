// CRCWordDump.h
// A native-only diagnostic (docs/headless-milestone.md, batch 25): writes every
// 32-bit word that one logic CRC (GameLogic::getCRC, in the logic update) adds,
// in order, together with a text file of markers (the section markers, each
// object's ID and template, each snapshot's type, the random seed), so that a
// recorded CRC can be tested against hypotheses about which words differ
// (Tests/Native/tools/crc_oracle.c). XferCRC's update is
// crc = rotl(crc, 1) + word, which can be run backwards from a recorded value.
//
// Enabled by the environment: RTS_CRC_DUMP_PREFIX=<path prefix> (a directory
// the engine may write, inside the driver's --root) and RTS_CRC_DUMP_FRAME=<N>:
// every logic CRC of frames 0..N is written to <prefix>.f<frame>.words (the
// words as XferCRC adds them, little-endian) and <prefix>.f<frame>.ctx (one
// "<word index> <marker>" line per marker). RTS_REPLAY_CRC_LOG=1 prints every
// replay CRC check (computed and recorded).
//
// Shared code calls it through the CRC_DUMP_* macros below, each written at
// the end or start of an existing statement line and without a semicolon of
// its own: Windows builds do not include this header and get the same macros
// empty (Common/CRCDebug.h), so those files keep every token and line number
// (__LINE__, which Windows debug builds pass to the memory pools and
// assertions), and their Windows text stays unchanged.
#pragma once

#ifndef _WIN32

/// In GameLogic::getCRC, after the XferCRC is opened: begins the dump of a
/// logic update's CRC.
#define CRC_DUMP_BEGIN(inLogicUpdate, frame, xfer) { if (inLogicUpdate) CRCWordDump::begin((frame), (xfer)); }
/// Before each object's snapshot: its ID and template.
#define CRC_DUMP_OBJECT(obj) { if (CRCWordDump::active()) CRCWordDump::mark("object %u %s", \
	(UnsignedInt)(obj)->getID(), (obj)->getTemplate()->getName().str()); }
/// After the random seed's CRC is taken: the base seed and the seed CRC.
#define CRC_DUMP_SEED(seed) { if (CRCWordDump::active()) CRCWordDump::mark("seed base %08X crc %08X", \
	GetGameLogicRandomSeed(), (seed)); }
/// After the final CRC is read: closes the dump.
#define CRC_DUMP_END(crc) { CRCWordDump::end(crc); }
/// RecorderClass::handleCRCMessage: one replay check, with RTS_REPLAY_CRC_LOG.
#define CRC_DUMP_REPLAY_CHECK(frame, computed, recorded) { CRCWordDump::replayCheck((frame), (computed), (recorded)); }

#include <cstdio>

namespace CRCWordDump
{
	extern FILE *TheWords;			///< the open words file, or null
	extern const void *TheOwner;	///< the XferCRC whose words are written
	extern unsigned long TheCount;	///< words written to it so far

	inline void word(const void *xfer, UnsignedInt w)
	{
		if (TheWords && xfer == TheOwner)
		{
			std::fwrite(&w, sizeof(w), 1, TheWords);
			++TheCount;
		}
	}

	inline bool active() { return TheWords != nullptr; }

	/// Opens the files for this frame's CRC (the words xfer adds) if the
	/// environment asks for it.
	void begin(UnsignedInt frame, const void *xfer);
	/// One marker line at the current word index (printf format).
	void mark(const char *format, ...);
	/// Closes the files, noting the CRC (as getCRC returns it).
	void end(UnsignedInt crc);
	/// With RTS_REPLAY_CRC_LOG set, prints "crc check: frame F computed C
	/// recorded R" (the recorded value is what crc_oracle.c tests against).
	void replayCheck(UnsignedInt frame, UnsignedInt computed, UnsignedInt recorded);
}

#endif
