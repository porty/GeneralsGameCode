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
#ifndef _WIN32
#include <stdint.h>
#endif

#if defined(_WIN32) && defined(_MSC_VER)
typedef __int64 DebugInt64;
typedef unsigned __int64 DebugUInt64;
#else
typedef long long DebugInt64;
typedef unsigned long long DebugUInt64;
#endif

#ifdef _WIN64
typedef DebugUInt64 DebugAddress;
#elif defined(_WIN32)
typedef unsigned DebugAddress;
#else
typedef uintptr_t DebugAddress;
#endif

#if !defined(_MSC_VER) || _MSC_VER > 1200
typedef char DebugAddressMustMatchPointerSize[sizeof(DebugAddress)==sizeof(void *) ? 1 : -1];
#endif
