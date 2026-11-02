/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#pragma once
#include <charconv>
#include <type_traits>
#include <cstring>

template<class T> char *DebugNativeNumber(T value, char *buffer, int radix)
{
  if (radix<2 || radix>36) { buffer[0]=0; return buffer; }
  // Match the CRT: a minus sign is only used in decimal notation.
  if constexpr (std::is_signed_v<T>)
    if (radix!=10)
      return DebugNativeNumber(static_cast<std::make_unsigned_t<T>>(value),buffer,radix);
  char temporary[sizeof(T)*8+2];
  auto result=std::to_chars(temporary,temporary+sizeof(temporary)-1,value,radix);
  *result.ptr=0;
  std::memcpy(buffer,temporary,static_cast<size_t>(result.ptr-temporary)+1);
  return buffer;
}
#define _itoa DebugNativeNumber
#define _ultoa DebugNativeNumber
#define _i64toa DebugNativeNumber
#define _ui64toa DebugNativeNumber
