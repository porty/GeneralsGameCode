// Legacy Windows UTF-16LE transfer boundary. Native strings retain wchar_t.
#ifndef LEGACY_UNICODE_H
#define LEGACY_UNICODE_H
#include <vector>
namespace LegacyUnicode {
template<class Char> bool encode(const Char* text, unsigned length, std::vector<unsigned char>& bytes) {
 bytes.clear();
 for (unsigned i=0; i<length; ++i) {
  unsigned long c=static_cast<unsigned long>(text[i]);
  if (c>0x10ffffUL) return false;
  if (c>0xffffUL) {
   c-=0x10000UL;
   unsigned hi=0xd800U+static_cast<unsigned>(c>>10);
   bytes.push_back(static_cast<unsigned char>(hi)); bytes.push_back(static_cast<unsigned char>(hi>>8));
   c=0xdc00U+(c&1023);
  }
  bytes.push_back(static_cast<unsigned char>(c)); bytes.push_back(static_cast<unsigned char>(c>>8));
 }
 return true;
}
// Never fails: units that cannot be encoded (wchar32 above U+10FFFF, which a
// 16-bit wchar_t cannot hold) become U+FFFD. For CRC input, which must not throw.
template<class Char> void encodeReplacing(const Char* text, unsigned length, std::vector<unsigned char>& bytes) {
 if (encode(text, length, bytes)) return;
 bytes.clear();
 std::vector<unsigned char> unit;
 for (unsigned i=0; i<length; ++i) {
  if (!encode(text+i, 1, unit)) { unit.clear(); unit.push_back(0xfd); unit.push_back(0xff); }
  bytes.insert(bytes.end(), unit.begin(), unit.end());
 }
}
template<class Char> bool decode(const unsigned char* bytes, unsigned units, std::vector<Char>& text) {
 text.clear();
 for (unsigned i=0; i<units; ++i) {
  unsigned c=bytes[2*i] | (unsigned(bytes[2*i+1])<<8);
  if (sizeof(Char)>2 && c>=0xd800 && c<=0xdbff && i+1<units) {
   unsigned low=bytes[2*i+2] | (unsigned(bytes[2*i+3])<<8);
   if (low>=0xdc00 && low<=0xdfff) { c=0x10000+((c-0xd800)<<10)+(low-0xdc00); ++i; }
  }
  text.push_back(static_cast<Char>(c));
 }
 text.push_back(0); return true;
}
}
#endif
