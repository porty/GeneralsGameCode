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
int main() {
 // Hand-derived Windows UTF16LE fixture: A, e-acute, U+1F600, raw high, raw low.
 const unsigned char golden[]={6,0x41,0,0xe9,0,0x3d,0xd8,0,0xde,0,0xd8,0,0xdc};
 UnicodeString s;
 s.value.push_back(0x41); s.value.push_back(0xe9);
#if WIDTH == 16
 s.value.push_back(0xd83d); s.value.push_back(0xde00);
#else
 s.value.push_back(0x1f600);
#endif
 s.value.push_back(0xd800); s.value.push_back(0xdc00);
 XferSave save; save.xferUnicodeString(&s);
 assert(save.data.size()==sizeof golden && !std::memcmp(&save.data[0],golden,sizeof golden));
 XferDeepCRC crc; crc.xferUnicodeString(&s); assert(crc.data==save.data);
 Xfer base; base.xferUnicodeString(&s); assert(base.data.size()==sizeof golden-1);
 XferLoad load; load.loading=true; load.data=save.data; load.xferUnicodeString(&s);
 XferSave again; again.xferUnicodeString(&s); assert(again.data==save.data);
 for(unsigned n=0;n<=256;++n) {
  s.value.assign(n,0xe9); XferSave a; XferDeepCRC b;
  bool failed=false; try {a.xferUnicodeString(&s);} catch(int) {failed=true;}
  assert(failed==(n>255));
  failed=false; try {b.xferUnicodeString(&s);} catch(int) {failed=true;} assert(failed==(n>255));
 }
 for(unsigned n=0;n<sizeof golden;++n) {
  XferLoad a; a.loading=true; a.data.assign(golden,golden+n);
  bool failed=false; try {a.xferUnicodeString(&s);} catch(int) {failed=true;} assert(failed);
 }
 const unsigned char embedded[]={3,65,0,0,0,66,0};
 XferLoad nulls; nulls.loading=true; nulls.data.assign(embedded,embedded+7); nulls.xferUnicodeString(&s); assert(s.getLength()==1);
#if !defined(REFERENCE) && WIDTH == 32
 // CRC inputs never throw for values a 16-bit wchar_t cannot hold; they hash as U+FFFD.
 s.value.assign(1,0x41); s.value.push_back(static_cast<WideChar>(0x110000));
 Xfer badBase; badBase.xferUnicodeString(&s);
 const unsigned char replaced[]={0x41,0,0xfd,0xff};
 assert(badBase.data.size()==4 && !std::memcmp(&badBase.data[0],replaced,4));
 XferDeepCRC badDeep; badDeep.xferUnicodeString(&s);
 assert(badDeep.data.size()==5 && badDeep.data[0]==2 && !std::memcmp(&badDeep.data[1],replaced,4));
#endif
 s.value.assign(1,0xd800); XferSave raw; raw.xferUnicodeString(&s); assert(raw.data[1]==0 && raw.data[2]==0xd8);
 return 0;
}
