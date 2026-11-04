#include <string>
#include <cassert>
#include <cstring>
class UnicodeString {
 std::wstring value;
public:
 explicit UnicodeString(const wchar_t* s):value(s){}
 const wchar_t* str() const {return value.c_str();}
};
#include "GameNetwork/LANWireString.h"
int main() {
 uint16_t field[5];
 LANWireString::write(field,L"A\U0001f600B");
 const unsigned char expected[]={65,0,0x3d,0xd8,0,0xde,66,0,0,0};
 assert(std::memcmp(field,expected,sizeof field)==0);
 assert(std::wstring(LANWireString::read(field).str())==L"A\U0001f600B");
 uint16_t small[2]; LANWireString::write(small,L"\U0001f600");
 assert(small[0]==0 && small[1]==0);
 unsigned char raw[]={0,0xd8,65,0,66,0,67,0,68,0};
 std::memcpy(field,raw,sizeof field);
 auto text=LANWireString::read(field);
 assert(text.str()[0]==0xd800 && std::wcslen(text.str())==5);
}
