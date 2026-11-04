#include <Common/LegacyUnicode.h>
#include <cassert>
#include <cstring>
#include <string>
#if defined(REFERENCE)
typedef wchar_t WideChar;
#elif WIDTH == 16
typedef unsigned short WideChar;
#else
typedef wchar_t WideChar;
#endif
typedef char Byte;
#define DEBUG_CRASH(x) ((void)0)
typedef int Int;
typedef unsigned char UnsignedByte;
const int XFER_STRING_ERROR = 1;
struct UnicodeString {
 std::basic_string<WideChar> value;
 const WideChar* str() const { return value.c_str(); }
 unsigned getLength() const { return value.size(); }
 void set(const WideChar* p) { value = p; }
};
struct Xfer {
 std::vector<unsigned char> data;
 unsigned pos; bool loading;
 Xfer():pos(0),loading(false) {}
 void xferImplementation(void* p, Int n) {
  if (loading) { if (pos+n>data.size()) throw 2; std::memcpy(p,&data[pos],n); pos+=n; }
  else { unsigned char* b=static_cast<unsigned char*>(p); data.insert(data.end(),b,b+n); }
 }
 void xferByte(Byte* p) { xferImplementation(p,1); }
 void xferUnsignedByte(UnsignedByte* p) { xferImplementation(p,1); }
 void xferUser(void* p,Int n) { xferImplementation(p,n); }
 void xferUnicodeString(UnicodeString*);
};
struct XferSave: Xfer { void xferUnicodeString(UnicodeString*); };
struct XferLoad: Xfer { void xferUnicodeString(UnicodeString*); };
struct XferDeepCRC: Xfer { void xferUnicodeString(UnicodeString*); };
#include "methods.inc"
#include <cstdio>
void dump(const std::vector<unsigned char>& v) {
 for(unsigned i=0;i<v.size();++i) std::printf("%02x",unsigned(v[i]));
 std::puts("");
}
int main() {
 for(unsigned c=0;c<8;++c) {
  UnicodeString s;
  const unsigned units[]={65,233,0xd83d,0xde00,0xd800,65,0xdc00};
  if(c==1) s.value.assign(1,65);
  if(c==2) s.value.assign(1,233);
  if(c==3) { s.value.push_back(0xd83d); s.value.push_back(0xde00); }
  if(c==4) for(unsigned j=4;j<7;++j) s.value.push_back(units[j]);
  if(c==5) { s.value.push_back(65); s.value.push_back(0); s.value.push_back(66); }
  if(c>=6) s.value.assign(c==6?254:255,233);
  XferSave save; save.xferUnicodeString(&s); dump(save.data);
  XferDeepCRC crc; crc.xferUnicodeString(&s); dump(crc.data);
  Xfer base; base.xferUnicodeString(&s); dump(base.data);
  XferLoad load; load.loading=true; load.data=save.data; load.xferUnicodeString(&s);
  XferSave again; again.xferUnicodeString(&s); dump(again.data);
 }
}
