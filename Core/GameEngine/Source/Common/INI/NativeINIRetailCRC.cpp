// The INI CRC as retail Generals 1.08 computes it (Common/NativeINIRetailCRC.h, batch 52b).
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#ifndef _WIN32

#include "Common/NativeINIRetailCRC.h"
#include "Common/INI.h"
#include "Common/XferCRC.h"

namespace
{
Xfer *s_owner = nullptr;			///< the INI CRC's Xfer, while it takes lines
XferCRC *s_crc = nullptr;			///< this CRC, meanwhile (no engine object kept past GameEngine::init)
UnsignedInt s_value = 0;
}

Int nativeINIRetailLineText(const char *raw, Int length, char *out)
{
	// Generals' readLine before 9be5485a4, character by character: isspace's characters became spaces (the
	// newline too, which ended the line), and from a semicolon on every character a terminator; the CRC took
	// the line up to its first terminator (strlen). A line the merged reader cuts at INI_MAX_CHARS_PER_LINE
	// ends where the original's did, which counted the newline among them: the next call starts at the same
	// byte. (A character above 127 is kept: VC6's isspace of a negative char reads before its table. None of
	// the 134 INI files in the Steam install's archives has one outside a comment, nor a control character
	// other than isspace's, so the two readers differ there only in the trailing space; batch 52b.)
	Int n = 0;
	for (Int i = 0; i < length; ++i)
	{
		const char c = raw[i];
		if (c == ';' || c == '\0')
			break;
		if (c == '\n')
		{
			out[n++] = ' ';
			break;
		}
		out[n++] = (c == '\t' || c == '\v' || c == '\f' || c == '\r') ? ' ' : c;
	}
	return n;
}

void nativeINIRetailBegin(Xfer *xfer)
{
	delete s_crc;
	s_crc = new XferCRC;
	s_crc->open("retailINICRC");
	s_owner = xfer;
	s_value = 0;
}

void nativeINIRetailLine(Xfer *xfer, const char *raw, Int length)
{
	if (s_crc == nullptr || xfer != s_owner)
		return;
	char line[INI_MAX_CHARS_PER_LINE + 2];
	if (length > Int(sizeof(line)))
		length = sizeof(line);
	const Int n = nativeINIRetailLineText(raw, length, line);
	s_crc->xferUser(line, n);
}

void nativeINIRetailEnd()
{
	if (s_crc == nullptr)
		return;
	s_crc->close();
	s_value = s_crc->getCRC();
	delete s_crc;
	s_crc = nullptr;
	s_owner = nullptr;
	DEBUG_LOG(("INI CRC as the original Generals reader computes it (retail 1.08) is 0x%8.8X", s_value));
}

UnsignedInt nativeINIRetailCRC()
{
	return s_value;
}

#endif // _WIN32
