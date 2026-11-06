/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// FILE: QuotedPrintable.cpp /////////////////////////////////////////////////////////
// Author: Matt Campbell, February 2002
// Description: Quoted-printable encode/decode
////////////////////////////////////////////////////////////////////////////
#ifdef _WIN32
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine
#else
#include "Precompiled/PreRTSPortable.h"
#endif

#include "Common/QuotedPrintable.h"
#include "Common/WideCharWire.h"

#include <vector>

#define MAGIC_CHAR '_'

// The Unicode forms are defined over UTF-16LE units, the bytes of the 2-byte
// Windows WideChar: every unit is two bytes, each written as itself if it is
// alphanumeric and as MAGIC_CHAR plus two hex digits otherwise, and the decoder
// rebuilds those bytes. On Windows the units are the string's own memory and the
// output is that of the original code; natively (4-byte WideChar) the string is
// converted to the same units (a character above U+FFFF is a surrogate pair, as
// Windows holds it) and decoded back from them (WideCharWire.h).
//
// The output buffers are static, as in the original. The encoder could write up
// to 1027 characters (a unit is six characters, and the bound was checked once
// per unit), past its 1024-byte buffer: the buffer now holds them, so the output
// is unchanged. The decoders never counted their output and wrote past their
// buffers for long input: they now stop where the buffer ends, which changes
// nothing for input that fit.

// takes an integer and returns an ASCII representation
static char intToHexDigit(int num)
{
	if (num<0 || num >15) return '\0';
	if (num<10)
	{
		return '0' + num;
	}
	return 'A' + (num-10);
}

// convert an ASCII representation of a hex digit into the digit itself
static int hexDigitToInt(char c)
{
	if (c <= '9' && c >= '0') return (c - '0');
	if (c <= 'f' && c >= 'a') return (c - 'a' + 10);
	if (c <= 'F' && c >= 'A') return (c - 'A' + 10);
	return 0;
}

// Convert unicode strings into ascii quoted-printable strings
AsciiString UnicodeStringToQuotedPrintable(UnicodeString original)
{
	static char dest[1024 + 3];
#ifdef _WIN32
	const unsigned char *src = reinterpret_cast<const unsigned char *>(original.str());
#else
	std::vector<unsigned char> units;
	LegacyUnicode::encodeReplacing(original.str(), original.getLength(), units);
	units.push_back(0);
	units.push_back(0);
	const unsigned char *src = &units[0];
#endif
	int i=0;
	while ( !(src[0]=='\0' && src[1]=='\0') && i<1021 )
	{
		if (!isalnum(*src))
		{
			dest[i++] = MAGIC_CHAR;
			dest[i++] = intToHexDigit((*src)>>4);
			dest[i++] = intToHexDigit((*src)&0xf);
		}
		else
		{
			dest[i++] = *src;
		}
		src ++;
		if (!isalnum(*src))
		{
			dest[i++] = MAGIC_CHAR;
			dest[i++] = intToHexDigit((*src)>>4);
			dest[i++] = intToHexDigit((*src)&0xf);
		}
		else
		{
			dest[i++] = *src;
		}
		src ++;
	}
	dest[i] = '\0';

	return dest;
}

// Convert ascii strings into ascii quoted-printable strings
AsciiString AsciiStringToQuotedPrintable(AsciiString original)
{
	static char dest[1024];
	const unsigned char *src = reinterpret_cast<const unsigned char *>(original.str());
	int i=0;
	while ( src[0]!='\0' && i<1021 )
	{
		if (!isalnum(*src))
		{
			dest[i++] = MAGIC_CHAR;
			dest[i++] = intToHexDigit((*src)>>4);
			dest[i++] = intToHexDigit((*src)&0xf);
		}
		else
		{
			dest[i++] = *src;
		}
		src ++;
	}
	dest[i] = '\0';

	return dest;
}

// Convert ascii quoted-printable strings into unicode strings
UnicodeString QuotedPrintableToUnicodeString(AsciiString original)
{
	static WideCharWire::Unit dest[1024];

	unsigned char *c = reinterpret_cast<unsigned char *>(dest);
	// Room for the terminating unit (two bytes) after the last decoded byte.
	const unsigned char *const end = reinterpret_cast<unsigned char *>(dest) + sizeof(dest) - 2;
	const unsigned char *src = reinterpret_cast<const unsigned char *>(original.str());

	while (*src && c < end)
	{
		if (*src == MAGIC_CHAR)
		{
			if (src[1] == '\0')
			{
				// string ends with MAGIC_CHAR
				break;
			}
			*c = hexDigitToInt(src[1]);
			src++;
			if (src[1] != '\0')
			{
				*c = *c<<4;
				*c = *c | hexDigitToInt(src[1]);
				src++;
			}
		}
		else
		{
			*c = *src;
		}
		src++;
		c++;
	}

	// Fixup odd-length strings
	if ((c-(unsigned char *)dest)%2)
	{
		// OK
	}
	else
	{
		*c = '\0';
		c++;
	}

	*c = 0;

	// (After an odd number of bytes the last unit has a 0 high byte and the text
	// runs on to the next 0 unit in the buffer, as in the original.)
#ifdef _WIN32
	return reinterpret_cast<const WideChar *>(dest);
#else
	Int units = 0;
	while (units < Int(ARRAY_SIZE(dest)) && dest[units] != 0)
		++units;
	std::vector<WideChar> text;
	WideCharWire::decode(reinterpret_cast<const unsigned char *>(dest), units, text);
	return UnicodeString(&text[0]);
#endif
}

// Convert ascii quoted-printable strings into ascii strings
AsciiString QuotedPrintableToAsciiString(AsciiString original)
{
	static char dest[1024];

	unsigned char *c = reinterpret_cast<unsigned char *>(dest);
	// Room for the terminator after the last decoded byte.
	const unsigned char *const end = reinterpret_cast<unsigned char *>(dest) + sizeof(dest) - 1;
	const unsigned char *src = reinterpret_cast<const unsigned char *>(original.str());

	while (*src && c < end)
	{
		if (*src == MAGIC_CHAR)
		{
			if (src[1] == '\0')
			{
				// string ends with MAGIC_CHAR
				break;
			}
			*c = hexDigitToInt(src[1]);
			src++;
			if (src[1] != '\0')
			{
				*c = *c<<4;
				*c = *c | hexDigitToInt(src[1]);
				src++;
			}
		}
		else
		{
			*c = *src;
		}
		src++;
		c++;
	}

	*c = 0;

	return dest;
}
