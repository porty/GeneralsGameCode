// CRCWordDump.h
// A native-only diagnostic (docs/headless-milestone.md, batch 25): writes every
// 32-bit word that one logic CRC (GameLogic::getCRC, in the logic update) adds,
// in order, together with a text file of markers (the section markers, each
// object's ID and template, each snapshot's type, the random seed), so that a
// recorded CRC can be tested against hypotheses about which words differ
// (Tests/Native/tools/crc_oracle.c). XferCRC's update is
// crc = rotl(crc, 1) + word, which can be run backwards from a recorded value.
//
// Enabled by the environment: RTS_CRC_DUMP_PREFIX=<path prefix> (in a
// directory that exists inside the driver's --root) and RTS_CRC_DUMP_FRAME=<N>
// (a frame number, digits only; anything else is refused with a message on
// stderr): every logic CRC computed in the logic update of frames 0..N (from
// RTS_CRC_DUMP_FROM if set, also a frame number) is
// written to <prefix>.f<frame>.words (the words as XferCRC adds them,
// little-endian) and <prefix>.f<frame>.ctx (one "<word index> <marker>" line
// per marker, the last "<count> end crc <CRC>", the CRC getCRC returned for
// these words). <frame> is the logic frame (GameLogic::getFrame()) when the
// CRC was computed. A frame can have more than one: debug builds compute a
// second at frame 0 (DeepCRCSanityCheck::reset, GameEngine.cpp, after the
// game's objects are gone: 753 words, no objects, in a Tournament Desert
// skirmish, where the game's frame-0 CRC, the one the driver reports, has
// 67492); the k-th of a frame (k >= 2) is <prefix>.f<frame>.<k>, so it does
// not overwrite the first, and the "end crc" line tells which CRC a file
// holds. Each file is created new
// (CRCWordDump.cpp: the name unlinked, then O_EXCL | O_NOFOLLOW), never
// written through a link or over an existing file; one that cannot be
// created is reported on stderr and that dump is skipped.
//
// RTS_REPLAY_CRC_LOG=1 prints every replay CRC check as "crc check: frame F
// computed C recorded R". F is the check's frame as the engine's mismatch
// message gives it (Recorder.cpp: getFrame() minus the CRC queue's size minus
// 1; 110 for 366648.rep's first check, which runs in frame 111), NOT the frame
// whose CRC is compared: the check compares the CRC computed at the last CRC
// interval before it (frame 100 for the first check of the GeneralsReplays
// recordings), so the dump that holds C is <prefix>.f100, not .f110 (its
// "end crc" line is C).
//
// Shared code calls it through the CRC_DUMP_* macros below, each written at
// the end or start of an existing statement line and without a semicolon of
// its own: Windows builds do not include this header and get the same macros
// empty (Common/CRCDebug.h), so those files keep every token and line number
// (__LINE__, which Windows debug builds pass to the memory pools and
// assertions), and their Windows text stays unchanged.
//
// Windows builds configured with RTS_DEBUG_CRC_WORD_DUMP=ON (cmake/
// config-debug.cmake; off by default) define RTS_CRC_WORD_DUMP and get the
// same dump, so that a VC6 build on Windows (or under Wine) can be compared with a
// native one word by word (docs/headless-milestone.md, batch 44). The
// prefix is then a Windows path (under Wine, Z:/... names a Unix path).
#pragma once

#if !defined(_WIN32) || defined(RTS_CRC_WORD_DUMP)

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
/// GameLogic::update, before the frame's own CRC (batch 44): with
/// RTS_CRC_DUMP_EVERY_FRAME=1, one more logic CRC in every frame of a game or
/// replay from RTS_CRC_DUMP_FROM (default 0) to RTS_CRC_DUMP_FRAME, its value
/// unused, so that every such frame has a dump (<prefix>.f<frame>; in a frame
/// whose own CRC is computed too, that one is <prefix>.f<frame>.2).
#define CRC_DUMP_EVERY_FRAME(logic, inGame) { if ((inGame) && CRCWordDump::everyFrame((logic)->getFrame())) \
	(logic)->getCRC(CRC_RECALC); }
/// XferCRC::xferSnapshot: a snapshot's type for its marker. Windows builds
/// with RTS_CRC_WORD_DUMP write "?": they are built without RTTI (VC6, no /GR).
#ifndef _WIN32
#define CRC_DUMP_TYPE_NAME(snapshotObject) typeid(snapshotObject).name()
#else
#define CRC_DUMP_TYPE_NAME(snapshotObject) "?"
#endif

#include <stdio.h>	// not <cstdio>: STLport's (VC6) clashes with Utility/stdio_adapter.h

namespace CRCWordDump
{
	extern FILE *TheWords;			///< the open words file, or null
	extern const void *TheOwner;	///< the XferCRC whose words are written
	extern unsigned long TheCount;	///< words written to it so far

	inline void word(const void *xfer, UnsignedInt w)
	{
		if (TheWords && xfer == TheOwner)
		{
			::fwrite(&w, sizeof(w), 1, TheWords);
			++TheCount;
		}
	}

	inline bool active() { return TheWords != nullptr; }

	/// Opens the files for this frame's CRC (the words xfer adds) if the
	/// environment asks for it.
	void begin(UnsignedInt frame, const void *xfer);
	/// CRCWordDump.cpp: creates the two files of this frame's next dump, if
	/// the environment asks for this frame; false (both null) otherwise.
	bool openFiles(UnsignedInt frame, FILE *&words, FILE *&marks);
	/// CRCWordDump.cpp: whether RTS_CRC_DUMP_EVERY_FRAME asks for an extra
	/// CRC (a dump) in this frame.
	bool everyFrame(UnsignedInt frame);
	/// One marker line at the current word index (printf format).
	void mark(const char *format, ...);
	/// Closes the files, noting the CRC (as getCRC returns it).
	void end(UnsignedInt crc);
	/// With RTS_REPLAY_CRC_LOG set, prints "crc check: frame F computed C
	/// recorded R" (the recorded value is what crc_oracle.c tests against; F
	/// is the check's frame, not the frame of the CRC it compares: see above).
	void replayCheck(UnsignedInt frame, UnsignedInt computed, UnsignedInt recorded);
}

#endif
