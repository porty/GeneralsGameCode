// WideChar wire formats natively (4-byte wchar_t) against the Windows reference:
// Reference/wide_wire_windows.txt holds the bytes the original code writes with
// the 2-byte wchar_t (Reference/wide_wire_capture.cpp under Wine) for chat text,
// WIDECHAR GameMessage arguments and replay header strings. This test writes the
// same text, spelled as native wide strings, through WideCharWire.h and the
// production network string helpers (NetPacketStructs.h), compares the bytes,
// and reads them back.
//
//   native_wide_char_wire_test REFERENCE.txt
#include "Headless/headless_startup.h"
#include "Reference/wide_wire_inputs.h"

#include "Common/WideCharWire.h"
#include "GameNetwork/NetPacketStructs.h"

#include <cstdio>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace {

typedef std::vector<unsigned char> Bytes;

std::string hex(const Bytes &bytes)
{
	std::string out;
	char buf[3];
	for (unsigned char b : bytes)
	{
		std::snprintf(buf, sizeof(buf), "%02X", b);
		out += buf;
	}
	return out.empty() ? std::string("-") : out;
}

int s_failures = 0;

void expect(bool condition, const std::string &what)
{
	if (!condition)
	{
		std::fprintf(stderr, "FAIL: %s\n", what.c_str());
		++s_failures;
	}
}

// NetPacketChatCommandData::getSize/copyBytes: the unit count byte (at most 255),
// then the units through the production writeStringWithoutNull.
Bytes chat(const UnicodeString &text)
{
	const size_t textLength = std::min<size_t>(network::unicodeUnitCount(text), 255);
	UnsignedByte buffer[1 + 2 * 255];
	size_t size = network::writePrimitive(buffer, static_cast<UnsignedByte>(textLength));
	size += network::writeStringWithoutNull(buffer + size, text, textLength);
	expect(size == 1 + textLength * WideCharWire::UnitBytes, "chat size matches getSize");
	return Bytes(buffer, buffer + size);
}

// ControlBarCallback's beacon text: one argument per UTF-16 unit and a 0 argument,
// each written as a wire unit (NetPacketStructs and Recorder).
Bytes args(const std::wstring &text, std::vector<WideCharWire::Unit> &units)
{
	WideCharWire::appendUnits(text.c_str(), static_cast<unsigned>(text.size()), units);
	units.push_back(WideCharWire::toUnit(L'\0'));
	Bytes out;
	for (WideCharWire::Unit unit : units)
	{
		UnsignedByte buffer[sizeof(unit)];
		network::writePrimitive(buffer, unit);
		out.insert(out.end(), buffer, buffer + sizeof(buffer));
	}
	return out;
}

// RecorderClass::writeUnicodeString.
Bytes header(const std::wstring &text)
{
	Bytes out;
	WideCharWire::encode(text.c_str(), static_cast<unsigned>(text.size()), static_cast<unsigned>(text.size()) * 2, out);
	out.push_back(0);
	out.push_back(0);
	return out;
}

void check(const char *name, const std::wstring &text, const std::wstring &expectedChat,
	const std::map<std::string, std::string> &reference)
{
	const std::string n(name);
	const UnicodeString unicode(text.c_str());
	const Bytes chatBytes = chat(unicode);
	std::vector<WideCharWire::Unit> units;
	const Bytes argBytes = args(text, units);
	const Bytes headerBytes = header(text);

	auto compare = [&](const std::string &key, const Bytes &bytes)
	{
		const auto it = reference.find(key);
		expect(it != reference.end() && it->second == hex(bytes),
			key + ": native " + hex(bytes) + " Windows " + (it == reference.end() ? "(missing)" : it->second));
	};
	compare("chat " + n, chatBytes);
	compare("args " + n, argBytes);
	compare("header " + n, headerBytes);

	// Reading back: the chat units through the production readStringWithoutNull.
	UnicodeString read;
	const size_t consumed = network::readStringWithoutNull(read, chatBytes[0],
		NetPacketBuf(chatBytes.data() + 1, chatBytes.size() - 1)); // data(): an empty text is one byte
	expect(consumed == chatBytes.size() - 1, "chat " + n + ": read size");
	expect(std::wstring(read.str()) == expectedChat, "chat " + n + ": read text");

	// The beacon arguments joined as GameLogic::onSetBeaconText does.
	std::vector<WideCharWire::Unit> received;
	for (WideCharWire::Unit unit : units)
		received.push_back(WideCharWire::toUnit(WideCharWire::fromUnit(unit)));
	std::vector<wchar_t> joined;
	WideCharWire::decodeUnits(received, joined);
	expect(std::wstring(&joined[0]) == text, "args " + n + ": joined text");
}

} // namespace

int main(int argc, char **argv)
{
	if (argc != 2)
	{
		std::fprintf(stderr, "usage: %s REFERENCE.txt\n", argv[0]);
		return 2;
	}
	std::map<std::string, std::string> reference;
	{
		std::ifstream in(argv[1]);
		for (std::string line; std::getline(in, line);)
		{
			if (line.compare(0, 1, "#") == 0) // provenance header
				continue;
			if (line.compare(0, 9, "windows: ") == 0)
			{
				expect(line.find("DIFFERENT") == std::string::npos, "Windows: " + line);
				continue;
			}
			const size_t space = line.rfind(' ');
			if (space != std::string::npos)
				reference[line.substr(0, space)] = line.substr(space + 1);
		}
	}
	expect(reference["sizeof(WideChar)"] == "2", "the reference was captured with a 2-byte WideChar");

	headless::Startup startup;
	startup.initMemory();
	{
		using namespace wide_wire_inputs;
		check("hello", L"Hello", L"Hello", reference);
		check("accent", L"Héllo \U0001F600", L"Héllo \U0001F600", reference);
		check("beacon", L"A\U0001F600B中", L"A\U0001F600B中", reference);
		check("long", std::wstring(kLongCount, L'a'), std::wstring(255, L'a'), reference);
		// 255 units keep the high surrogate of the pair (a lone unit, as on Windows).
		check("cut", std::wstring(kCutPrefix, L'a') + L"\U0001F600",
			std::wstring(kCutPrefix, L'a') + wchar_t(0xD83D), reference);
		check("empty", L"", L"", reference);

		// A code point that cannot be one unit: toUnit replaces it.
		expect(WideCharWire::toUnit(static_cast<wchar_t>(0x1F600)) == 0xFFFD, "toUnit of a non-BMP character");
		expect(WideCharWire::unitCount(L"\U0001F600", 1) == 2, "a non-BMP character is two units");
	}
	// Releases the GlobalData that GameDebugInit's startup parse created.
	startup.shutdownFileSystems();
	startup.shutdownMemory();

	if (s_failures == 0)
		std::printf("wide char wire: %zu reference lines match\n", reference.size());
	return s_failures == 0 ? 0 : 1;
}
