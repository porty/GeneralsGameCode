#include "Utility/compat.h"
#include "Utility/compiler_compat.h"
#include "Utility/string_compat.h"
#include <cstring>
#include <cwchar>
extern "C" char *_strlwr(char *);
static void __fastcall f(int) {}
int main()
{
	char s[] = "AbC";
	f(1);
	if (_strlwr(s)[0] != 'a') return 1;
	// _itoa/itoa as the MSVC CRT formats them.
	char buffer[40];
	if (std::strcmp(itoa(0, buffer, 10), "0") != 0) return 2;
	if (std::strcmp(itoa(-123, buffer, 10), "-123") != 0) return 3;
	if (std::strcmp(itoa(-2147483647 - 1, buffer, 10), "-2147483648") != 0) return 4;
	if (std::strcmp(_itoa(255, buffer, 16), "ff") != 0) return 5;
	if (std::strcmp(_itoa(-1, buffer, 16), "ffffffff") != 0) return 6;
	if (std::strcmp(_itoa(5, buffer, 2), "101") != 0) return 7;
	if (std::strcmp(_itoa(5, buffer, 1), "") != 0) return 8;
	if (_wtoi(L"  42x") != 42 || _wtoi(L"-7") != -7) return 9;
	if (!iswascii(L'A') || iswascii(0xE9)) return 10;
	__int64 wide = 1;
	if (sizeof(wide) != 8 || (wide << 40) >> 40 != 1) return 11;
	return 0;
}
