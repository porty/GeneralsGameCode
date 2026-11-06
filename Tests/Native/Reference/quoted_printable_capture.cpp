// Windows reference for QuotedPrintable: the Windows code as it was before the
// native rewrite (extract_original.py quoted, from the commit reference.sh
// names), with the 2-byte wchar_t, over quoted_printable_inputs.h. Built with
// i686 MinGW and run under Wine by reference.sh; its output is
// quoted_printable_windows.txt, which native_quoted_printable compares with the
// production code natively.
//
// The rewritten code (the checked-out QuotedPrintable.cpp, its Windows branch)
// runs on the same input in its own namespace; the "windows:" line states
// whether it wrote exactly what the original did (the native test skips it).
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

typedef wchar_t WideChar;

// The engine string types, reduced to what QuotedPrintable.cpp uses.
class AsciiString
{
public:
	AsciiString(const char *s) : m_s(s) {}
	const char *str() const { return m_s.c_str(); }
private:
	std::string m_s;
};

class UnicodeString
{
public:
	UnicodeString(const WideChar *s) : m_s(s) {}
	const WideChar *str() const { return m_s.c_str(); }
	unsigned getLength() const { return static_cast<unsigned>(m_s.size()); }
private:
	std::wstring m_s;
};

#include "original_quoted.inc"
#include "quoted_printable_inputs.h"

#include "Common/WideCharWire.h"
namespace rewritten {
#include "rewritten_quoted.inc"
}

using namespace quoted_printable_inputs;

static std::string orDash(const char *s)
{
	return *s ? std::string(s) : std::string("-");
}

static std::string unitsLine(const char *tag, unsigned index, const UnicodeString &s)
{
	char buf[32];
	std::sprintf(buf, "%s %u ", tag, index);
	std::string line(buf);
	if (s.getLength() == 0)
		line += "-";
	for (unsigned i = 0; i < s.getLength(); ++i)
	{
		std::sprintf(buf, "%04X", static_cast<unsigned>(s.str()[i]));
		line += buf;
	}
	return line;
}

static std::string bytesLine(const char *tag, unsigned index, const AsciiString &s)
{
	char buf[32];
	std::sprintf(buf, "%s %u ", tag, index);
	std::string line(buf);
	const unsigned char *p = reinterpret_cast<const unsigned char *>(s.str());
	if (*p == 0)
		line += "-";
	for (; *p; ++p)
	{
		std::sprintf(buf, "%02X", *p);
		line += buf;
	}
	return line;
}

static std::string textLine(const char *tag, unsigned index, const AsciiString &s)
{
	char buf[32];
	std::sprintf(buf, "%s %u ", tag, index);
	return std::string(buf) + orDash(s.str());
}

// Every result line, in input order, from one implementation.
template <typename U2Q, typename A2Q, typename Q2U, typename Q2A>
static std::vector<std::string> run(U2Q u2q, A2Q a2q, Q2U q2u, Q2A q2a)
{
	std::vector<std::string> lines;
	std::string encoded[kUnicodeCount + 1];
	for (unsigned i = 0; i <= kUnicodeCount; ++i)
	{
		std::wstring text;
		if (i < kUnicodeCount)
			text.assign(reinterpret_cast<const wchar_t *>(kUnicode[i].units), kUnicode[i].count);
		else
			text.assign(kLongUnits, L'a');
		encoded[i] = u2q(UnicodeString(text.c_str())).str();
		lines.push_back(textLine("u2qp", i, AsciiString(encoded[i].c_str())));
	}
	for (unsigned i = 0; i < kAsciiCount + 2; ++i)
	{
		std::string text = i < kAsciiCount ? std::string(kAscii[i]) : std::string(kLongAscii, i == kAsciiCount ? 'a' : '_');
		lines.push_back(textLine("a2qp", i, a2q(AsciiString(text.c_str()))));
	}
	for (unsigned i = 0; i <= kUnicodeCount; ++i)
		lines.push_back(unitsLine("qp2u-round", i, q2u(AsciiString(encoded[i].c_str()))));
	for (unsigned i = 0; i < kToUnicodeCount; ++i)
		lines.push_back(unitsLine("qp2u", i, q2u(AsciiString(kToUnicode[i]))));
	for (unsigned i = 0; i < kToAsciiCount; ++i)
		lines.push_back(bytesLine("qp2a", i, q2a(AsciiString(kToAscii[i]))));
	return lines;
}

int main()
{
	const std::vector<std::string> original = run(UnicodeStringToQuotedPrintable, AsciiStringToQuotedPrintable,
		QuotedPrintableToUnicodeString, QuotedPrintableToAsciiString);
	const std::vector<std::string> rewrite = run(rewritten::UnicodeStringToQuotedPrintable,
		rewritten::AsciiStringToQuotedPrintable, rewritten::QuotedPrintableToUnicodeString,
		rewritten::QuotedPrintableToAsciiString);
	for (size_t i = 0; i < original.size(); ++i)
		std::printf("%s\n", original[i].c_str());
	std::printf("windows: rewritten code %s\n", original == rewrite ? "same" : "DIFFERENT");
	return 0;
}
