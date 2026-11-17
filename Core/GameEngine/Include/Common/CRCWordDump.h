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
// "<word index> <marker>" line per marker). Windows builds do not compile it.
#pragma once

#ifndef _WIN32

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
}

#endif
