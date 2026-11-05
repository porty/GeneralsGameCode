// Synthetic text for the WideChar wire reference (UTF-16 units, as the 2-byte
// Windows wchar_t holds them): compiled into the Windows capture and into the
// native test, which spells the same text as native wide strings.
#ifndef RTS_WIDE_WIRE_INPUTS_H
#define RTS_WIDE_WIRE_INPUTS_H

namespace wide_wire_inputs {

// "Hello"
static const unsigned short kHello[] = { 0x48, 0x65, 0x6C, 0x6C, 0x6F };
// "Héllo " U+1F600: a surrogate pair at the end.
static const unsigned short kAccentEmoji[] = { 0x48, 0xE9, 0x6C, 0x6C, 0x6F, 0x20, 0xD83D, 0xDE00 };
// "A" U+1F600 "B" U+4E2D: beacon text sent as WIDECHAR arguments.
static const unsigned short kBeacon[] = { 0x41, 0xD83D, 0xDE00, 0x42, 0x4E2D };

// Chat text longer than the 255 unit limit: kLongCount units of 'a', or 254 of
// 'a' then U+1F600 (the limit cuts the pair after its high surrogate).
static const unsigned kLongCount = 300;
static const unsigned kCutPrefix = 254;

} // namespace wide_wire_inputs

#endif
