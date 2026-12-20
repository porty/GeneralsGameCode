/*
**	Copyright 2026 TheSuperHackers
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

#include <stddef.h>

// Shared project wide-character type, a UTF-16 code unit on Windows. It matches ICU's UChar there.
// Windows keeps wchar_t, which is 16-bit there, so wide literals and Win32 APIs work unchanged.
// The native (Linux, macOS) engine keeps wchar_t too, a 32-bit codepoint there: its wide literals
// and the C library's wide functions need it, and what leaves the process is UTF-16
// (Common/WideCharWire.h). Upstream's char16_t (#3732) has never been compiled with the engine.
typedef wchar_t unichar;
