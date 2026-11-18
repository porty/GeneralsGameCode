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

// LoadLibrary / GetProcAddress / FreeLibrary for native builds of the
// renderer (D3D8Shim/Win32.h). DX8Wrapper::Init loads D3D8.DLL and looks up
// Direct3DCreate8: natively the shim is that library, so the name D3D8.DLL
// (in any case, with or without a directory) gives a handle of the shim's
// own whose Direct3DCreate8 is the shim's. Any other name is dlopen'd, as
// Utility/dynlib_compat.h does for the engine's tool DLL probes.

#include "d3d8.h"

#include "Utility/executable_path.h"

#include <cstring>
#include <dlfcn.h>
#include <strings.h>

namespace
{

/// The shim's module handle: an address of the shim's, never one dlopen gives.
char g_shimModule;

bool isD3D8(LPCSTR name)
{
	if (!name)
		return false;
	const char *base = name;
	for (const char *p = name; *p; ++p)
		if (*p == '/' || *p == '\\')
			base = p + 1;
	return strcasecmp(base, "d3d8.dll") == 0 || strcasecmp(base, "d3d8") == 0;
}

} // namespace

namespace d3d8shim_win32
{

HMODULE LoadLibraryA(LPCSTR name)
{
	if (!name)
		return nullptr;
	if (isD3D8(name))
		return &g_shimModule;
	return dlopen(name, RTLD_NOW | RTLD_LOCAL);
}

FARPROC GetProcAddress(HMODULE module, LPCSTR name)
{
	if (!module || !name)
		return nullptr;
	if (module == &g_shimModule)
		return std::strcmp(name, "Direct3DCreate8") == 0 ? reinterpret_cast<FARPROC>(&Direct3DCreate8) : nullptr;
	return reinterpret_cast<FARPROC>(dlsym(module, name));
}

BOOL FreeLibrary(HMODULE module)
{
	if (!module)
		return FALSE;
	if (module == &g_shimModule)
		return TRUE;
	return dlclose(module) == 0 ? TRUE : FALSE;
}

} // namespace d3d8shim_win32

DWORD GetModuleFileNameA(HMODULE module, LPSTR buffer, DWORD size)
{
	if (module != nullptr || buffer == nullptr || size == 0)
		return 0;
	char path[4096];
	if (!getExecutablePath(path, sizeof(path)))
		return 0;
	const size_t length = std::strlen(path);
	if (length >= size)
	{
		std::memcpy(buffer, path, size - 1);
		buffer[size - 1] = 0;
		return size;
	}
	std::memcpy(buffer, path, length + 1);
	return DWORD(length);
}
