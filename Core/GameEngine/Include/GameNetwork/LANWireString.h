#pragma once
#include "Precompiled/stdint_adapter.h" // VC6 has no <cstdint>
#include <string.h>
#include <vector>
#include "Common/LegacyUnicode.h"

// Packed wire fields may be unaligned. Access their UTF-16LE bytes explicitly.
namespace LANWireString {
inline void writeN(uint16_t* dest, unsigned N, const wchar_t* source) {
 memset(dest, 0, N*sizeof(uint16_t));
 unsigned out = 0;
 for (; *source; ++source) {
  std::vector<unsigned char> bytes;
  if (!LegacyUnicode::encode(source, 1, bytes)) break;
  unsigned units = static_cast<unsigned>(bytes.size()/2);
  if (units == 0) continue;
  if (out + units >= N) break;
  // &v[0] rather than v.data(): VC6's std::vector has no data().
  memcpy(reinterpret_cast<unsigned char*>(dest) + out*2, &bytes[0], bytes.size());
  out += units;
 }
}
inline UnicodeString readN(const uint16_t* source, unsigned N) {
 const unsigned char* bytes = reinterpret_cast<const unsigned char*>(source);
 unsigned units = 0;
 while (units < N && (bytes[units*2] || bytes[units*2+1])) ++units;
 std::vector<wchar_t> native;
 LegacyUnicode::decode(bytes, units, native);
 if (native.empty()) native.push_back(0);
 return UnicodeString(&native[0]);
}
#if defined(_MSC_VER) && _MSC_VER < 1300
// VC6 cannot deduce N from a uint16_t (&)[N] parameter: the array type is
// deduced whole and its length taken from sizeof.
template<class A> void write(A& dest, const wchar_t* source, unsigned = 0) { writeN(dest, sizeof(A)/sizeof(uint16_t), source); }
template<class A> UnicodeString read(const A& source) { return readN(source, sizeof(A)/sizeof(uint16_t)); }
#else
template<unsigned N> void write(uint16_t (&dest)[N], const wchar_t* source, unsigned = N) { writeN(dest, N, source); }
template<unsigned N> UnicodeString read(const uint16_t (&source)[N]) { return readN(source, N); }
#endif
}
