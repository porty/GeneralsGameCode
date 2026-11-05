/*
**	Command & Conquer Generals Zero Hour(tm)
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

#ifdef __cplusplus

	#include "CppMacros.h"
	#include "CppTypes.h"

	// Clang with libstdc++ (seen with Clang 19 on Linux): a precompiled header
	// that includes <stdlib.h> without <string> breaks every unit that then
	// includes <string> and is compiled to an object. The error is "reference to
	// '__builtin_va_list' is ambiguous" in c++locale.h, followed by
	// "cannot initialize a parameter of type '__va_list_tag *'". -fsyntax-only
	// passes. With <string> already in the header, the PCH works. This header is
	// the first entry of every precompiled header here. GCC, MSVC and libc++ are
	// not affected.
	#if defined(__clang__) && !defined(_MSC_VER)
		#include <cstddef> // defines __GLIBCXX__ for libstdc++
		#if defined(__GLIBCXX__)
			#include <string>
		#endif
	#endif

#else

	#if !(defined(_MSC_VER) && _MSC_VER < 1300)
		#include <stdbool.h>
	#endif

#endif // __cplusplus

#include "unichar.h"
#include "stdint_adapter.h"


#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN // Exclude rarely-used stuff from Windows headers
#endif

#ifndef NOMINMAX
#define NOMINMAX // Exclude min/max macros from Windows headers
#endif

#endif // _WIN32
