// UTF-16 boundary for WideChar data in replays and network packets.
//
// The formats were defined by the 2-byte Windows wchar_t: a GameMessage WIDECHAR
// argument is one 16-bit unit, and chat text is a run of 16-bit units after a
// unit count. Natively wchar_t is 4 bytes (UTF-32), so these paths go through
// fixed-width UTF-16 units here instead of sizeof(WideChar). On Windows every
// function is the identity on the units (LegacyUnicode copies 16-bit values
// unchanged), so the bytes written and the strings read are those of the
// original code. Units are stored in host order, like every other packet and
// replay field (all supported targets are little endian).
//
// A GameMessage WIDECHAR argument carries one UTF-16 unit on every platform: text
// sent that way is split into units by encode() (surrogate pairs become two
// arguments natively) and joined by decode().
#ifndef WIDE_CHAR_WIRE_H
#define WIDE_CHAR_WIRE_H

#include "Precompiled/stdint_adapter.h" // VC6 has no <cstdint>
#include "Common/LegacyUnicode.h"

#include <vector>

namespace WideCharWire {

typedef uint16_t Unit;
enum { UnitBytes = 2 };

// The wire unit of one WIDECHAR argument. A value above U+FFFF (only possible with
// a 4-byte wchar_t, and only if the text was not split with encode()) becomes U+FFFD.
inline Unit toUnit(wchar_t c)
{
	const unsigned long value = static_cast<unsigned long>(c);
	return value > 0xFFFFUL ? static_cast<Unit>(0xFFFD) : static_cast<Unit>(value);
}

inline wchar_t fromUnit(Unit unit)
{
	return static_cast<wchar_t>(unit);
}

// Appends the UTF-16 units of text[0..length) to units. Code points above U+10FFFF
// (a 4-byte wchar_t only) become U+FFFD.
inline void appendUnits(const wchar_t *text, unsigned length, std::vector<Unit> &units)
{
	std::vector<unsigned char> bytes;
	LegacyUnicode::encodeReplacing(text, length, bytes);
	for (size_t i = 0; i + 1 < bytes.size(); i += 2)
		units.push_back(static_cast<Unit>(bytes[i] | (bytes[i + 1] << 8)));
}

// The number of UTF-16 units of text[0..length).
inline unsigned unitCount(const wchar_t *text, unsigned length)
{
	std::vector<Unit> units;
	appendUnits(text, length, units);
	return static_cast<unsigned>(units.size());
}

// The first maxUnits UTF-16 units of text[0..length) as UTF-16LE bytes (a
// surrogate pair cut at the limit loses its low half, as Windows text cut at the
// same unit does). Returns the number of units.
inline unsigned encode(const wchar_t *text, unsigned length, unsigned maxUnits, std::vector<unsigned char> &bytes)
{
	LegacyUnicode::encodeReplacing(text, length, bytes);
	if (bytes.size() > static_cast<size_t>(maxUnits) * UnitBytes)
		bytes.resize(static_cast<size_t>(maxUnits) * UnitBytes);
	return static_cast<unsigned>(bytes.size() / UnitBytes);
}

// Native text from units UTF-16LE units (surrogate pairs combined where wchar_t
// can hold them; lone surrogates kept). text ends with a 0 terminator.
inline void decode(const unsigned char *bytes, unsigned units, std::vector<wchar_t> &text)
{
	LegacyUnicode::decode(bytes, units, text);
}

// Native text from a run of units (WIDECHAR arguments); text ends with a 0 terminator.
inline void decodeUnits(const std::vector<Unit> &units, std::vector<wchar_t> &text)
{
	std::vector<unsigned char> bytes;
	for (size_t i = 0; i < units.size(); ++i)
	{
		bytes.push_back(static_cast<unsigned char>(units[i]));
		bytes.push_back(static_cast<unsigned char>(units[i] >> 8));
	}
	LegacyUnicode::decode(bytes.empty() ? static_cast<const unsigned char *>(0) : &bytes[0],
		static_cast<unsigned>(units.size()), text);
}

} // namespace WideCharWire

#endif
