/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 TheSuperHackers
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

// This file contains string macros and alias functions to help compiling on non-windows platforms
#pragma once
#include <ctype.h>
#include <strings.h> // strcasecmp, strncasecmp

typedef const char* LPCSTR;
typedef char* LPSTR;

// String functions
extern "C" inline char *_strlwr(char *str) {
  for (int i = 0; str[i] != '\0'; i++) {
    str[i] = tolower(str[i]);
  }
  return str;
}

#define strlwr _strlwr
// MSVC (including VC6) and MinGW provide _stricmp natively; this is the shim for
// glibc and macOS, so engine code can use _stricmp on every platform.
#define _stricmp strcasecmp
#define _strnicmp strncasecmp
#define stricmp strcasecmp
#define strnicmp strncasecmp
#define strcmpi strcasecmp

// _itoa / itoa (MSVC CRT): base 10 prints negative values with a sign; other
// bases print the 32-bit two's complement bits, as the CRT does. Bases outside
// 2..36 give an empty string.
inline char *_itoa(int value, char *buffer, int radix)
{
  if (radix < 2 || radix > 36) {
    buffer[0] = '\0';
    return buffer;
  }
  const bool negative = radix == 10 && value < 0;
  unsigned int magnitude = negative ? 0u - static_cast<unsigned int>(value) : static_cast<unsigned int>(value);
  char digits[33];
  int count = 0;
  do {
    const unsigned int digit = magnitude % static_cast<unsigned int>(radix);
    digits[count++] = static_cast<char>(digit < 10 ? '0' + digit : 'a' + digit - 10);
    magnitude /= static_cast<unsigned int>(radix);
  } while (magnitude != 0);
  char *out = buffer;
  if (negative)
    *out++ = '-';
  while (count > 0)
    *out++ = digits[--count];
  *out = '\0';
  return buffer;
}
#define itoa _itoa

