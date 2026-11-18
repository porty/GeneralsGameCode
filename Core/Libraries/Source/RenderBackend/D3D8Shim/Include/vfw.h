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

// <vfw.h> (Video for Windows, the AVIFile subset) for native builds of the
// renderer: the types the frame grabber (framgrab.h: FrameGrabClass, which
// ww3d.cpp holds for movie capture) stores and the AVIFile functions
// FramGrab.cpp calls. The functions are declared only: there is no native
// AVI writer, so a link of FramGrab.cpp names them (docs/renderer-backend-
// design.md, "The D3D8 compatibility shim": the plan is FrameGrabClass's
// raw-frame mode natively, AVI capture left to Windows).

#pragma once

#include "windows.h"

typedef DWORD FOURCC;
#ifndef mmioFOURCC
#define mmioFOURCC(ch0, ch1, ch2, ch3) MAKEFOURCC(ch0, ch1, ch2, ch3)
#endif
#define streamtypeVIDEO mmioFOURCC('v', 'i', 'd', 's')
#define AVIIF_KEYFRAME 0x00000010L
#define OF_READ 0x00000000
#define OF_WRITE 0x00000001
#define OF_CREATE 0x00001000

typedef struct _AVISTREAMINFOA
{
	DWORD fccType, fccHandler, dwFlags, dwCaps;
	WORD wPriority, wLanguage;
	DWORD dwScale, dwRate, dwStart, dwLength, dwInitialFrames, dwSuggestedBufferSize, dwQuality, dwSampleSize;
	RECT rcFrame;
	DWORD dwEditCount, dwFormatChangeCount;
	char szName[64];
} AVISTREAMINFOA, *LPAVISTREAMINFOA;
typedef AVISTREAMINFOA AVISTREAMINFO;

typedef struct IAVIFile *PAVIFILE;
typedef struct IAVIStream *PAVISTREAM;

void AVIFileInit();
void AVIFileExit();
HRESULT AVIFileOpenA(PAVIFILE *file, LPCSTR fileName, UINT mode, void *handler);
#define AVIFileOpen AVIFileOpenA
HRESULT AVIFileCreateStreamA(PAVIFILE file, PAVISTREAM *stream, AVISTREAMINFOA *info);
#define AVIFileCreateStream AVIFileCreateStreamA
HRESULT AVIStreamSetFormat(PAVISTREAM stream, LONG position, void *format, LONG formatSize);
HRESULT AVIStreamWrite(PAVISTREAM stream, LONG start, LONG samples, void *buffer, LONG bufferSize, DWORD flags,
	LONG *samplesWritten, LONG *bytesWritten);
ULONG AVIStreamRelease(PAVISTREAM stream);
ULONG AVIFileRelease(PAVIFILE file);
