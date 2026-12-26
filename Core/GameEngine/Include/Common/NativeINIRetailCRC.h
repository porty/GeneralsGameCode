// The INI CRC as retail Generals 1.08 computes it (batch 52b): native builds
// only, called by the native shadows of INI.cpp and Generals' GameEngine.cpp
// (Core/Libraries/Source/NativeShadow).
//
// The INI CRC (GlobalData::m_iniCRC) is an XferCRC of every line INI::readLine
// hands out while the engine loads the INI files it covers. Upstream's
// 9be5485a4 (#2143) merged Generals' readLine into Zero Hour's, which changed
// the bytes of each line it CRCs in Generals: the original reader kept the
// newline as a trailing space (isspace made it one; only a comment's
// characters and that newline turned into terminators) and changed only
// isspace's characters (tab, line feed, vertical tab, form feed, carriage
// return) to spaces, where the merged one ends the line at the newline and
// changes every character from 1 to 31. The parsed values are the same; the
// CRC is not. On the retail data this source computes 0x98FA8CC7, and so does
// the VC6 build of it, where retail Generals 1.08 sends 0x772766FB (its six
// recordings in GeneralsReplays). A LAN host compares the INI CRC of a join,
// so neither lets the other in (docs/upstream-bugs.md).
//
// Natively, Generals computes both: the INI CRC as before, and alongside it
// this one from the same lines as the original reader would have given them
// (NativeLANBuild.h accepts either and asks with either). Zero Hour's reader
// was this one before #2143 too: its CRC did not change, and nothing here runs.
#pragma once

#ifndef _WIN32

#include "Lib/BaseType.h"

class Xfer;

/// Generals' GameEngine::init: the lines XFER (the INI CRC's) receives from here on are CRC'd the original way too.
void nativeINIRetailBegin(Xfer *xfer);

/// INI::readLine: RAW (LENGTH bytes) is what this call read from the file, its newline included; XFER the load's.
void nativeINIRetailLine(Xfer *xfer, const char *raw, Int length);

/// Generals' GameEngine::init, where the INI CRC is taken: this one is taken too.
void nativeINIRetailEnd();

/// The INI CRC the original Generals reader gives these files; 0 when none was computed (Zero Hour).
UnsignedInt nativeINIRetailCRC();

/// The line the original Generals reader gives for RAW (LENGTH bytes, read by one call of INI::readLine) in OUT,
/// which has room for LENGTH bytes; returns its length (the bytes the INI CRC gets).
Int nativeINIRetailLineText(const char *raw, Int length, char *out);

#endif // _WIN32
