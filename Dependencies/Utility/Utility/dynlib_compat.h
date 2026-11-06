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

// LoadLibrary/GetProcAddress/FreeLibrary over dlopen for native (non-Windows)
// builds: the optional tool DLLs the engine probes for (ScriptEngine's
// DebugWindow.dll and ParticleEditor.dll, VTune). The Windows tools do not
// exist natively, so the probes find nothing unless a native library of that
// file name is provided. Include it only where those calls are used, natively.
#pragma once

#ifndef _WIN32

#include <dlfcn.h>
#include <stdint.h>

typedef void *HMODULE;
typedef intptr_t (*FARPROC)();

inline HMODULE LoadLibrary(const char *name) { return dlopen(name, RTLD_NOW | RTLD_LOCAL); }
#define LoadLibraryA LoadLibrary
inline FARPROC GetProcAddress(HMODULE module, const char *name)
{
	return module != nullptr ? reinterpret_cast<FARPROC>(dlsym(module, name)) : nullptr;
}
inline int FreeLibrary(HMODULE module) { return module != nullptr && dlclose(module) == 0; }

#endif // !_WIN32
