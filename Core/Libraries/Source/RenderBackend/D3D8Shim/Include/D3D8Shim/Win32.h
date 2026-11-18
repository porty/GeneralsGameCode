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

// The Win32 base types, COM declarations and the few Win32 functions the
// Direct3D 8 headers and the renderer (WW3D2) use, for native builds
// (docs/renderer-backend-design.md, "The D3D8 compatibility shim").
//
// Native only: this directory is on the include path of native builds with
// RTS_BUILD_RENDER_BACKEND on, never of a Windows build. The types are the
// ones the port already uses natively, value for value, so that a unit seeing
// both this header and the port's own (WWLib/bittype.h, Utility/*_compat.h)
// sees one type per name: DWORD and ULONG are 32 bits (uint32_t), LONG and
// HRESULT int32_t (Windows' long is 32 bits on every Windows target), and
// LARGE_INTEGER is Utility/time_compat.h's.

#pragma once

#ifdef _WIN32
#error "D3D8Shim/Win32.h is for native builds; Windows builds use the platform's headers"
#endif

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cwchar>

#include "Utility/compat.h"			// __forceinline, LARGE_INTEGER, Sleep, timeGetTime, string names
#include "Utility/hresult_compat.h"	// HRESULT, S_OK, E_FAIL, MAKE_HRESULT, SUCCEEDED, FAILED

// ---------------------------------------------------------------------------
// Base types (the same underlying types as WWLib/bittype.h and the compat headers)

typedef uint32_t DWORD;
typedef unsigned short WORD;
typedef unsigned char BYTE;
typedef int BOOL;
typedef unsigned int UINT;
typedef uint32_t ULONG;
typedef int32_t LONG;
typedef int INT;
typedef float FLOAT;
typedef unsigned short USHORT;
typedef short SHORT;
typedef char CHAR;
typedef unsigned char UCHAR;
typedef void VOID;
typedef void *LPVOID;
typedef const void *LPCVOID;
typedef void *PVOID;
typedef char *LPSTR;
typedef const char *LPCSTR;
typedef DWORD *LPDWORD;
typedef WORD *LPWORD;
typedef BYTE *LPBYTE;
typedef LONG *LPLONG;
typedef BOOL *LPBOOL;
typedef int64_t LONGLONG;
typedef uint64_t ULONGLONG;
typedef uint64_t DWORDLONG;
typedef uintptr_t UINT_PTR;
typedef intptr_t INT_PTR;
typedef uintptr_t ULONG_PTR;
typedef intptr_t LONG_PTR;
typedef uintptr_t DWORD_PTR;
typedef ULONG_PTR SIZE_T;
typedef UINT_PTR WPARAM;
typedef LONG_PTR LPARAM;
typedef LONG_PTR LRESULT;
typedef DWORD COLORREF;
typedef WORD ATOM;

// Handles: distinct pointer types where Windows has them (STRICT), void* where
// the port already declares one (Utility/dynlib_compat.h's HMODULE).
typedef void *HANDLE;
typedef void *HMODULE;
typedef HMODULE HINSTANCE;
typedef intptr_t (*FARPROC)();
typedef struct HWND__ *HWND;
typedef struct HDC__ *HDC;
typedef struct HMONITOR__ *HMONITOR;
typedef struct HGDIOBJ__ *HGDIOBJ;
typedef struct HFONT__ *HFONT;
typedef struct HBITMAP__ *HBITMAP;
typedef struct HBRUSH__ *HBRUSH;
typedef struct HPEN__ *HPEN;
typedef struct HRGN__ *HRGN;
typedef struct HPALETTE__ *HPALETTE;
typedef struct HICON__ *HICON;
typedef HICON HCURSOR;
typedef struct HMENU__ *HMENU;
typedef struct HKEY__ *HKEY;

#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif
#ifndef CONST
#define CONST const
#endif
#ifndef WINAPI
#define WINAPI
#endif
#ifndef CALLBACK
#define CALLBACK
#endif
#ifndef APIENTRY
#define APIENTRY
#endif
#ifndef STDAPI
#define STDAPI extern "C" HRESULT
#endif
#ifndef FAR
#define FAR
#endif
#ifndef NEAR
#define NEAR
#endif
#ifndef MAX_PATH
#define MAX_PATH 260
#endif

#define LOWORD(l) ((WORD)(((DWORD_PTR)(l)) & 0xffff))
#define HIWORD(l) ((WORD)((((DWORD_PTR)(l)) >> 16) & 0xffff))
#define LOBYTE(w) ((BYTE)(((DWORD_PTR)(w)) & 0xff))
#define HIBYTE(w) ((BYTE)((((DWORD_PTR)(w)) >> 8) & 0xff))
#define MAKEWORD(a, b) ((WORD)(((BYTE)(((DWORD_PTR)(a)) & 0xff)) | ((WORD)((BYTE)(((DWORD_PTR)(b)) & 0xff))) << 8))
#define MAKELONG(a, b) ((LONG)(((WORD)(((DWORD_PTR)(a)) & 0xffff)) | ((DWORD)((WORD)(((DWORD_PTR)(b)) & 0xffff))) << 16))
#define RGB(r, g, b) ((COLORREF)(((BYTE)(r) | ((WORD)((BYTE)(g)) << 8)) | (((DWORD)(BYTE)(b)) << 16)))
#define GetRValue(rgb) (LOBYTE(rgb))
#define GetGValue(rgb) (LOBYTE(((WORD)(rgb)) >> 8))
#define GetBValue(rgb) (LOBYTE((rgb) >> 16))
#ifndef MAKEFOURCC
#define MAKEFOURCC(ch0, ch1, ch2, ch3) \
	((DWORD)(BYTE)(ch0) | ((DWORD)(BYTE)(ch1) << 8) | ((DWORD)(BYTE)(ch2) << 16) | ((DWORD)(BYTE)(ch3) << 24))
#endif

// Memory (winnt.h's macros)
#define ZeroMemory(dest, len) memset((dest), 0, (len))
#define FillMemory(dest, len, fill) memset((dest), (fill), (len))
#define CopyMemory(dest, src, len) memcpy((dest), (src), (len))
#define MoveMemory(dest, src, len) memmove((dest), (src), (len))

// ---------------------------------------------------------------------------
// Geometry and GDI data

typedef struct tagRECT { LONG left, top, right, bottom; } RECT, *PRECT, *LPRECT;
typedef const RECT *LPCRECT;
typedef struct tagPOINT { LONG x, y; } POINT, *PPOINT, *LPPOINT;
typedef struct tagSIZE { LONG cx, cy; } SIZE, *PSIZE, *LPSIZE;
typedef struct tagPALETTEENTRY { BYTE peRed, peGreen, peBlue, peFlags; } PALETTEENTRY, *PPALETTEENTRY, *LPPALETTEENTRY;
typedef struct _RGNDATAHEADER { DWORD dwSize, iType, nCount, nRgnSize; RECT rcBound; } RGNDATAHEADER, *PRGNDATAHEADER;
typedef struct _RGNDATA { RGNDATAHEADER rdh; char Buffer[1]; } RGNDATA, *PRGNDATA, *LPRGNDATA;

// ---------------------------------------------------------------------------
// COM

typedef struct _GUID
{
	DWORD Data1;
	WORD Data2;
	WORD Data3;
	BYTE Data4[8];
} GUID, IID, CLSID;
typedef GUID *LPGUID;
typedef const GUID *LPCGUID;
typedef const GUID &REFGUID;
typedef const IID &REFIID;
typedef const CLSID &REFCLSID;

inline bool operator==(const GUID &a, const GUID &b) { return std::memcmp(&a, &b, sizeof(GUID)) == 0; }
inline bool operator!=(const GUID &a, const GUID &b) { return !(a == b); }
#define IsEqualGUID(a, b) ((a) == (b))
#define IsEqualIID(a, b) ((a) == (b))

#ifndef DEFINE_GUID
#define DEFINE_GUID(name, l, w1, w2, b1, b2, b3, b4, b5, b6, b7, b8) \
	static const GUID name = { l, w1, w2, { b1, b2, b3, b4, b5, b6, b7, b8 } }
#endif

#ifndef interface
#define interface struct
#endif
#define STDMETHODCALLTYPE
#define STDMETHODVCALLTYPE
#define STDMETHOD(method) virtual HRESULT method
#define STDMETHOD_(type, method) virtual type method
#define STDMETHODIMP HRESULT
#define STDMETHODIMP_(type) type
#define PURE = 0
#define THIS_
#define THIS void
#define DECLARE_INTERFACE(iface) interface iface
#define DECLARE_INTERFACE_(iface, base) interface iface : public base

// HRESULTs beyond hresult_compat.h's (winerror.h values)
#ifndef E_NOTIMPL
#define E_NOTIMPL ((HRESULT)0x80004001u)
#endif
#ifndef E_NOINTERFACE
#define E_NOINTERFACE ((HRESULT)0x80004002u)
#endif
#ifndef E_POINTER
#define E_POINTER ((HRESULT)0x80004003u)
#endif
#ifndef E_OUTOFMEMORY
#define E_OUTOFMEMORY ((HRESULT)0x8007000Eu)
#endif
#ifndef E_INVALIDARG
#define E_INVALIDARG ((HRESULT)0x80070057u)
#endif
#ifndef FACILITY_WIN32
#define FACILITY_WIN32 7
#endif

/// The root of the COM interfaces the shim implements (IDirect3D8, the
/// device, the resources). No virtual destructor, as in COM: objects are
/// destroyed by their last Release.
interface IUnknown
{
	virtual HRESULT QueryInterface(REFIID riid, void **object) = 0;
	virtual ULONG AddRef() = 0;
	virtual ULONG Release() = 0;
};
typedef IUnknown *LPUNKNOWN;
DEFINE_GUID(IID_IUnknown, 0x00000000, 0x0000, 0x0000, 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46);
interface IDispatch;	// OLE automation: only named (dx8webbrowser.h's callback signature)
typedef IDispatch *LPDISPATCH;

// ---------------------------------------------------------------------------
// Dynamic libraries. The renderer loads D3D8.DLL and looks up Direct3DCreate8
// (DX8Wrapper::Init): the shim answers those two names itself (the library
// is the shim: Direct3DCreate8 below); any other name goes to dlopen/dlsym
// as Utility/dynlib_compat.h does. Defined in the shim library, in a
// namespace of its own brought in by using-declarations: their linker names
// differ from dynlib_compat.h's inline GetProcAddress / FreeLibrary (the same
// signatures at global scope), so linking the engine's units with the shim
// cannot silently replace one definition by the other; a unit including both
// headers does not compile (a using-declaration and a function of the same
// signature in one scope). native_d3d8_shim_clash checks both.

namespace d3d8shim_win32
{
HMODULE LoadLibraryA(LPCSTR name);
FARPROC GetProcAddress(HMODULE module, LPCSTR name);
BOOL FreeLibrary(HMODULE module);
} // namespace d3d8shim_win32
using d3d8shim_win32::LoadLibraryA;
using d3d8shim_win32::GetProcAddress;
using d3d8shim_win32::FreeLibrary;
#define LoadLibrary LoadLibraryA
