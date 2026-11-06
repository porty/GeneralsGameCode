// Synthetic input for the QuotedPrintable reference: Unicode text as UTF-16
// units (as the 2-byte Windows wchar_t holds it) and quoted-printable strings,
// compiled into the Windows capture and into native_quoted_printable, which
// run them in this order (the decoders' output buffers are static, and an
// odd-length Unicode decode reads what an earlier call left there).
#ifndef RTS_QUOTED_PRINTABLE_INPUTS_H
#define RTS_QUOTED_PRINTABLE_INPUTS_H

namespace quoted_printable_inputs {

struct Units
{
	const unsigned short *units;
	unsigned count;
};

static const unsigned short kHello[] = { 'H', 'e', 'l', 'l', 'o', '1', '2', '3' };
// "H\u00e9llo " U+1F600: a surrogate pair.
static const unsigned short kAccentEmoji[] = { 0x48, 0xE9, 0x6C, 0x6C, 0x6F, 0x20, 0xD83D, 0xDE00 };
static const unsigned short kPunctuation[] = { 'A', '_', 'B', '=', 'C', ' ', '-', '~' };
static const unsigned short kCJK[] = { 0x4E2D, 0x6587 };
// A lone high surrogate, then 'x'.
static const unsigned short kLoneSurrogate[] = { 0xD83D, 'x' };
// Units with a 0 low byte, and U+3041, whose two bytes are both alphanumeric ("A0").
static const unsigned short kZeroLowByte[] = { 0x0100, 0x3041, 0xFF00 };

static const Units kUnicode[] =
{
	{ kHello, 0 },
	{ kHello, sizeof(kHello) / sizeof(kHello[0]) },
	{ kAccentEmoji, sizeof(kAccentEmoji) / sizeof(kAccentEmoji[0]) },
	{ kPunctuation, sizeof(kPunctuation) / sizeof(kPunctuation[0]) },
	{ kCJK, sizeof(kCJK) / sizeof(kCJK[0]) },
	{ kLoneSurrogate, sizeof(kLoneSurrogate) / sizeof(kLoneSurrogate[0]) },
	{ kZeroLowByte, sizeof(kZeroLowByte) / sizeof(kZeroLowByte[0]) },
};
static const unsigned kUnicodeCount = sizeof(kUnicode) / sizeof(kUnicode[0]);
// Then kLongUnits units of 'a': 1020 characters, the longest output that ends
// before the encoder's bound (longer text wrote past the original buffer, so it
// has no Windows reference; native_quoted_printable checks it separately).
static const unsigned kLongUnits = 255;

static const char *const kAscii[] =
{
	"",
	"abc123",
	"a b_c=d\xE9\xFF",
	"~!@#$%^&*()",
};
static const unsigned kAsciiCount = sizeof(kAscii) / sizeof(kAscii[0]);
// Then kLongAscii characters of 'a' and of '_' (cut at the encoder's bound).
static const unsigned kLongAscii = 1100;

// Decoded as Unicode, after the encoder's output for each kUnicode entry.
static const char *const kToUnicode[] =
{
	"",
	"_",
	"Ab_",
	"_4",
	"_zz_00",
	"_e9_00_3d_D8_00_DE",
	"A0_00_01",
	"abcd",
	"abc",
};
static const unsigned kToUnicodeCount = sizeof(kToUnicode) / sizeof(kToUnicode[0]);

static const char *const kToAscii[] =
{
	"",
	"abc",
	"_41_42",
	"_",
	"a_",
	"_4",
	"_zz9",
	"%_7e_7E_C3_A9",
};
static const unsigned kToAsciiCount = sizeof(kToAscii) / sizeof(kToAscii[0]);

} // namespace quoted_printable_inputs

#endif
