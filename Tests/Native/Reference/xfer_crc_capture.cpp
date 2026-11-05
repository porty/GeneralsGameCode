// Windows reference capture for the INI CRC: the original EA XferCRC, Xfer typed
// members and INI::readLine (extracted verbatim by extract_original.py) over the
// synthetic inputs in xfer_crc_inputs.h, with stand-ins for the engine types
// they touch. Built with i686 MinGW (C++98, 32-bit Windows ABI) and run under
// Wine by reference.sh; its output is xfer_crc_windows.txt, which the native
// test native_xfer_crc compares with the production code's results.
#include <winsock2.h> // htonl, as the original
#include <bitset>
#include <cstdio>
#include <cstring>
#include <string>

typedef int Int;
typedef unsigned int UnsignedInt;
typedef long long Int64;
typedef unsigned short UnsignedShort;
typedef unsigned char UnsignedByte;
typedef UnsignedByte XferVersion;
typedef float Real;
typedef bool Bool;
typedef char Byte;
#define DEBUG_CRASH(m) ((void)0)
#define DEBUG_ASSERTCRASH(c, m) ((void)0)
enum XferMode { XFER_INVALID, XFER_SAVE, XFER_LOAD, XFER_CRC };
enum XferStatus { XFER_INVALID_VERSION = 1, XFER_UNKNOWN_STRING, XFER_MODE_UNKNOWN };

struct AsciiString
{
	std::string value;
	AsciiString() {}
	AsciiString(const char *s) : value(s) {}
	const char *str() const { return value.c_str(); }
	Int getLength() const { return Int(value.size()); }
};

// Original Zero Hour: UPGRADE_MAX_COUNT 128, BitFlags holding only a std::bitset.
struct UpgradeMaskType
{
	std::bitset<128> m_bits;
	Bool testForAll(const UpgradeMaskType &that) const { return (m_bits & that.m_bits) == that.m_bits; }
	void set(const UpgradeMaskType &that) { m_bits |= that.m_bits; }
	void clear() { m_bits.reset(); }
};
struct UpgradeTemplate
{
	UpgradeTemplate *friend_getNext() { return 0; }
	UpgradeMaskType getUpgradeMask() const { return UpgradeMaskType(); }
	AsciiString getUpgradeName() const { return AsciiString(); }
};
struct UpgradeCenter
{
	UpgradeTemplate *firstUpgradeTemplate() { return 0; }
	const UpgradeTemplate *findUpgrade(const AsciiString &) const { return 0; }
};
static UpgradeCenter *TheUpgradeCenter = 0;

class Xfer
{
public:
	Xfer() : m_xferMode(XFER_CRC) {}
	virtual ~Xfer() {}
	XferMode getXferMode() const { return m_xferMode; }
	void xferVersion(XferVersion *versionData, XferVersion currentVersion);
	void xferInt(Int *intData);
	void xferInt64(Int64 *int64Data);
	void xferUnsignedInt(UnsignedInt *unsignedIntData);
	void xferUnsignedShort(UnsignedShort *unsignedShortData);
	void xferReal(Real *realData);
	void xferAsciiString(AsciiString *asciiStringData);
	void xferUser(void *data, Int dataSize);
	void xferUpgradeMask(UpgradeMaskType *upgradeMaskData);
protected:
	virtual void xferImplementation(void *data, Int dataSize) = 0;
	XferMode m_xferMode;
};

class XferCRC : public Xfer
{
public:
	XferCRC() : m_crc(0) {}
	UnsignedInt getCRC(void);
protected:
	virtual void xferImplementation(void *data, Int dataSize);
	void addCRC(UnsignedInt val);
	UnsignedInt m_crc;
};

// The original INI file reads through File::read into an 8 KB buffer.
struct MemoryFile
{
	const char *data; Int size; Int pos;
	Int read(void *out, Int bytes)
	{
		Int n = size - pos < bytes ? size - pos : bytes;
		std::memcpy(out, data + pos, n);
		pos += n;
		return n;
	}
};

static Xfer *s_xfer = 0;

class INI
{
public:
	enum { INI_MAX_CHARS_PER_LINE = 1028, INI_READ_BUFFER = 8192 };
	INI(MemoryFile *file) : m_file(file), m_readBufferNext(0), m_readBufferUsed(0), m_endOfFile(false), m_lineNum(0) {}
	void readLine(void);
	Bool isEOF() const { return m_endOfFile; }
	Int getLineNum() const { return m_lineNum; }
private:
	MemoryFile *m_file;
	char m_readBuffer[INI_READ_BUFFER];
	Int m_readBufferNext, m_readBufferUsed;
	Bool m_endOfFile;
	Int m_lineNum;
	AsciiString m_filename;
	char m_buffer[INI_MAX_CHARS_PER_LINE + 1];
};

#include "original.inc"
#include "xfer_crc_inputs.h"

using namespace xfer_crc_inputs;

// INI::load reads every line up to the end of the file, whatever the blocks
// parse, so the CRC of a file is readLine's output for each of its lines.
static void loadIni(XferCRC &crc, const IniFile &file)
{
	MemoryFile memory = { file.data, Int(file.size), 0 };
	INI ini(&memory);
	s_xfer = &crc;
	while (!ini.isEOF())
		ini.readLine();
	s_xfer = 0;
}

int main()
{
	for (unsigned length = 0; length <= kRawMaxLength; ++length)
	{
		unsigned char bytes[16];
		for (unsigned i = 0; i < length; ++i)
			bytes[i] = UnsignedByte(i + 1);
		XferCRC crc;
		crc.xferUser(bytes, Int(length));
		std::printf("raw %u %08X\n", length, crc.getCRC());
	}
	for (unsigned i = 0; i < sizeof(kInts) / sizeof(kInts[0]); ++i)
	{
		XferCRC crc; Int v = kInts[i]; crc.xferInt(&v);
		std::printf("int %d %08X\n", kInts[i], crc.getCRC());
	}
	for (unsigned i = 0; i < sizeof(kUnsignedInts) / sizeof(kUnsignedInts[0]); ++i)
	{
		XferCRC crc; UnsignedInt v = kUnsignedInts[i]; crc.xferUnsignedInt(&v);
		std::printf("unsigned %u %08X\n", kUnsignedInts[i], crc.getCRC());
	}
	for (unsigned i = 0; i < sizeof(kReals) / sizeof(kReals[0]); ++i)
	{
		XferCRC crc; Real v = kReals[i]; crc.xferReal(&v);
		std::printf("real %d %08X\n", int(i), crc.getCRC());
	}
	for (unsigned i = 0; i < sizeof(kUnsignedShorts) / sizeof(kUnsignedShorts[0]); ++i)
	{
		XferCRC crc; UnsignedShort v = kUnsignedShorts[i]; crc.xferUnsignedShort(&v);
		std::printf("ushort %u %08X\n", unsigned(kUnsignedShorts[i]), crc.getCRC());
	}
	{
		XferCRC crc; Int64 v = 0x0123456789ABCDEFLL; crc.xferInt64(&v);
		std::printf("int64 0123456789ABCDEF %08X\n", crc.getCRC());
	}
	{
		XferCRC crc; AsciiString s("GameData"); crc.xferAsciiString(&s);
		std::printf("ascii GameData %08X\n", crc.getCRC());
	}
	{
		// A running CRC: every value above in one session, high bit rotation included.
		XferCRC crc;
		for (unsigned i = 0; i < sizeof(kInts) / sizeof(kInts[0]); ++i) { Int v = kInts[i]; crc.xferInt(&v); }
		for (unsigned i = 0; i < sizeof(kReals) / sizeof(kReals[0]); ++i) { Real v = kReals[i]; crc.xferReal(&v); }
		unsigned char bytes[] = { 0xFF, 0x80, 0x7F };
		crc.xferUser(bytes, 3);
		std::printf("sequence %08X\n", crc.getCRC());
	}
	{
		XferCRC crc; UpgradeMaskType mask;
		for (unsigned i = 0; i < sizeof(kUpgradeBits) / sizeof(kUpgradeBits[0]); ++i)
			mask.m_bits.set(kUpgradeBits[i]);
		crc.xferUpgradeMask(&mask);
		std::printf("upgrademask %08X\n", crc.getCRC());
	}
	for (unsigned i = 0; i < sizeof(kIniFiles) / sizeof(kIniFiles[0]); ++i)
	{
		XferCRC crc;
		loadIni(crc, kIniFiles[i]);
		std::printf("ini %s %08X\n", kIniFiles[i].name, crc.getCRC());
	}
	{
		// GameEngine::init: Default\GameData then the GameData override into one CRC.
		XferCRC crc;
		loadIni(crc, kIniFiles[0]);
		loadIni(crc, kIniFiles[1]);
		std::printf("gamedata %08X\n", crc.getCRC());
	}
	{
		XferCRC crc;
		for (unsigned i = 0; i < sizeof(kStartupSequence) / sizeof(kStartupSequence[0]); ++i)
			loadIni(crc, kIniFiles[kStartupSequence[i]]);
		std::printf("startup %08X\n", crc.getCRC());
	}
	return 0;
}
