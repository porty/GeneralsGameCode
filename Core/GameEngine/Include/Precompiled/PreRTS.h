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

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// This file contains all the header files that shouldn't change frequently.
// Be careful what you stick in here, because putting files that change often in here will
// tend to cheese people's goats.
//
// Windows: PreRTSWindows.h (system headers) followed by PreRTSPortable.h (engine
// headers). Native (non-Windows) builds get PreRTSPortable.h alone, so a unit that
// includes PreRTS.h (and the game libraries' precompiled header) builds natively.

#pragma once

#ifdef _WIN32
#include "PreRTSWindows.h"
#endif
#include "PreRTSPortable.h"

#if defined(__GNUC__) && defined(_WIN32)
    #pragma GCC diagnostic pop
#endif
