// Synthetic inputs for the INI/XferCRC reference: compiled into the Windows
// reference capture (original EA code, i686 MinGW, C++98) and into the native
// tests that run the production code over the same data. No retail assets.
#ifndef RTS_XFER_CRC_INPUTS_H
#define RTS_XFER_CRC_INPUTS_H

namespace xfer_crc_inputs {

// native_headless_main --selftest: Data\INI\Default\GameData.ini (in INIZH.big),
// then the loose Data\INI\GameData.ini override, in GameEngine::init order.
static const char kDefaultGameData[] =
	"; synthetic default game data\r\n"
	"GameData\r\n"
	"  Gravity = -1.0\r\n"
	"  MaxCameraHeight = 310.0\r\n"
	"  UseFPSLimit = Yes\r\n"
	"  FramesPerSecondLimit = 30\r\n"
	"End\r\n";
static const char kGameDataOverride[] =
	"GameData\r\n"
	"  MaxCameraHeight = 400.0\r\n"
	"End\r\n";

// Line handling that reaches the CRC: comments (whole line and trailing, with
// text after the ';'), blank lines, CR/LF and LF endings, control characters
// turned into spaces, lengths of every residue mod 4, no trailing newline.
static const char kLines[] =
	"; leading comment line\r\n"
	"\r\n"
	"Test First ; trailing comment\r\n"
	"  Value = 1\r\n"
	"  Value = 22\n"
	"  Value = 333\x0b\r\n"
	"  Text = abc\r\n"
	"  Text = a;b\r\n"
	"End\r\n"
	"\n"
	"Test Second\n"
	"  Value=-7\n"
	"End"; // no trailing newline

struct IniFile { const char *name; const char *data; unsigned size; };
// sizeof - 1: the INI file contents without the literal's terminator.
static const IniFile kIniFiles[] =
{
	{ "Default/GameData.ini", kDefaultGameData, sizeof(kDefaultGameData) - 1 },
	{ "GameData.ini", kGameDataOverride, sizeof(kGameDataOverride) - 1 },
	{ "Lines.ini", kLines, sizeof(kLines) - 1 },
};

// Raw xferUser buffers: bytes 0x01.. of every length 0..9 (all tails mod 4).
static const unsigned kRawMaxLength = 9;

// Typed values hashed by Xfer's typed members.
static const int kInts[] = { 0, 1, -1, 0x12345678, (int)0x80000000 };
static const unsigned kUnsignedInts[] = { 0u, 0xFFFFFFFFu, 0xDEADBEEFu };
static const float kReals[] = { 0.0f, 1.5f, -0.1f, 30.0f };
static const unsigned short kUnsignedShorts[] = { 0, 1, 0xFFFF };
// Bits set in a Zero Hour upgrade mask (128 bits originally, 16 bytes CRC'd).
static const int kUpgradeBits[] = { 0, 5, 31, 32, 63, 64, 100, 127 };

} // namespace xfer_crc_inputs

#endif
