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

// The AVIFile subset of <vfw.h> natively: what FrameGrabClass
// (FramGrab.cpp, WW3D's movie capture) calls, as an uncompressed AVI writer
// (RIFF 'AVI ': hdrl with avih, one strl with strh and strf (the
// BITMAPINFOHEADER the stream's format names), movi with one '00db' chunk a
// frame, idx1), finished when the file is released. Writing only: a file
// opened without OF_WRITE | OF_CREATE is AVIERR_UNSUPPORTED; one stream a
// file, a video stream. Natively nothing feeds frames yet
// (WW3D::Update_Movie_Capture is Windows-only), so a capture writes a valid
// AVI of no frames; FrameGrabClass needs these calls to succeed (its
// failure path frees a bitmap pointer it never set).
//
// As AVIFile's: the file and its stream are reference counted, the stream
// holding a reference to its file, so they may be released in either order
// (the file is finished when the last reference goes). AVIFileOpen with
// OF_CREATE makes a new file without following a link: an existing file or
// link at the name is removed first (the directory entry, never a link's
// target), anything else (a directory) is refused. An AVI 1.0 file's sizes
// and offsets are 32-bit: a frame that would take the file past 4 GiB is
// refused (AVIERR_FILEWRITE) and the file stays valid. No exception leaves
// these calls (the shim's rule since batch 34b): an allocation that fails is
// AVIERR_MEMORY before anything of that call reaches the file, and the
// release that finishes a file allocates nothing but the headers it may
// still have to write (a failure there leaves the file unfinished, still
// closed and freed).

#include "vfw.h"

#include "D3D8Shim/Window.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <new>
#include <stdexcept>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

// vfw.h's MAKE_AVIERR(n): SEVERITY_ERROR, FACILITY_ITF, 0x4000 + n.
#define AVIERR_OK 0
#define AVIERR_UNSUPPORTED HRESULT(0x80044065)	// 101
#define AVIERR_MEMORY HRESULT(0x80044067)		// 103
#define AVIERR_BADPARAM HRESULT(0x8004406A)		// 106
#define AVIERR_FILEWRITE HRESULT(0x8004406E)		// 110
#define AVIERR_FILEOPEN HRESULT(0x8004406F)		// 111

struct IAVIStream;

struct IAVIFile
{
	FILE *file = nullptr;
	bool failed = false;
	IAVIStream *stream = nullptr;
	ULONG refs = 1;		///< the caller's, and one for the stream while it lives
};

struct IAVIStream
{
	IAVIFile *owner = nullptr;
	AVISTREAMINFOA info = {};
	std::vector<uint8_t> format;		///< the stream's format (a BITMAPINFOHEADER)
	bool headerWritten = false;
	long riffSizeAt = 0, avihAt = 0, strhAt = 0, moviSizeAt = 0, moviAt = 0;
	struct Entry { uint32_t offset, size; };
	std::vector<Entry> index;
	uint32_t largest = 0;
	ULONG refs = 1;
	bool released = false;
};

namespace
{

int g_initCount = 0;
uint64_t g_sizeLimit = 0xffffffffu;	///< RIFF's 32-bit sizes (d3d8shim::setAviSizeLimit lowers it for tests)

/// Creates NAME for writing, new: never through a link, a file or link
/// already there removed first.
FILE *createNew(const char *name)
{
	for (int attempt = 0; attempt < 2; ++attempt)
	{
		const int fd = ::open(name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666);
		if (fd >= 0)
		{
			FILE *f = ::fdopen(fd, "wb");
			if (!f)
				::close(fd);
			return f;
		}
		struct stat st;
		if (errno != EEXIST || attempt > 0 || ::lstat(name, &st) != 0 || !(S_ISREG(st.st_mode) || S_ISLNK(st.st_mode)) || ::unlink(name) != 0)
			return nullptr;
	}
	return nullptr;
}

void put32(std::vector<uint8_t> &v, uint32_t x)
{
	for (int i = 0; i < 4; ++i)
		v.push_back(uint8_t(x >> (8 * i)));
}
void put16(std::vector<uint8_t> &v, uint16_t x)
{
	v.push_back(uint8_t(x));
	v.push_back(uint8_t(x >> 8));
}
void fourcc(std::vector<uint8_t> &v, const char *f)
{
	v.insert(v.end(), f, f + 4);
}

bool write(IAVIFile &f, const void *p, size_t n)
{
	if (!f.failed && n > 0 && std::fwrite(p, 1, n, f.file) != n)
		f.failed = true;
	return !f.failed;
}

bool write(IAVIFile &f, const std::vector<uint8_t> &v)
{
	return write(f, v.data(), v.size());
}

/// X little-endian at P (4 bytes).
void le32(uint8_t *p, uint32_t x)
{
	for (int i = 0; i < 4; ++i)
		p[i] = uint8_t(x >> (8 * i));
}

bool patch32(IAVIFile &f, long at, uint32_t x)
{
	uint8_t b[4];
	le32(b, x);
	if (f.failed || std::fseek(f.file, at, SEEK_SET) != 0)
		return f.failed = true, false;
	return write(f, b, sizeof(b));
}

uint32_t microsecondsPerFrame(const AVISTREAMINFOA &i)
{
	return i.dwRate ? uint32_t(uint64_t(1000000) * i.dwScale / i.dwRate) : 0;
}

/// The headers up to the 'movi' list's type, with sizes patched on release.
bool writeHeader(IAVIStream &s)
{
	IAVIFile &f = *s.owner;
	const uint32_t width = uint32_t(s.info.rcFrame.right - s.info.rcFrame.left);
	const uint32_t height = uint32_t(s.info.rcFrame.bottom - s.info.rcFrame.top);
	std::vector<uint8_t> v;
	fourcc(v, "RIFF");
	s.riffSizeAt = 4;
	put32(v, 0);
	fourcc(v, "AVI ");
	// hdrl: avih (56) + strl list (4 + 8 + 56 + 8 + format)
	const uint32_t strlSize = 4 + 8 + 56 + 8 + uint32_t(s.format.size()) + (s.format.size() & 1);
	fourcc(v, "LIST");
	put32(v, 4 + 8 + 56 + 8 + strlSize);
	fourcc(v, "hdrl");
	fourcc(v, "avih");
	put32(v, 56);
	s.avihAt = long(v.size());
	put32(v, microsecondsPerFrame(s.info));
	put32(v, 0);			// dwMaxBytesPerSec
	put32(v, 0);			// dwPaddingGranularity
	put32(v, 0x10);		// AVIF_HASINDEX
	put32(v, 0);			// dwTotalFrames (patched)
	put32(v, 0);			// dwInitialFrames
	put32(v, 1);			// dwStreams
	put32(v, 0);			// dwSuggestedBufferSize (patched)
	put32(v, width);
	put32(v, height);
	for (int i = 0; i < 4; ++i)
		put32(v, 0);
	fourcc(v, "LIST");
	put32(v, strlSize);
	fourcc(v, "strl");
	fourcc(v, "strh");
	put32(v, 56);
	s.strhAt = long(v.size());
	put32(v, s.info.fccType);
	put32(v, s.info.fccHandler);
	put32(v, s.info.dwFlags);
	put16(v, s.info.wPriority);
	put16(v, s.info.wLanguage);
	put32(v, s.info.dwInitialFrames);
	put32(v, s.info.dwScale);
	put32(v, s.info.dwRate);
	put32(v, s.info.dwStart);
	put32(v, 0);			// dwLength (patched)
	put32(v, 0);			// dwSuggestedBufferSize (patched)
	put32(v, s.info.dwQuality);
	put32(v, s.info.dwSampleSize);
	put16(v, uint16_t(s.info.rcFrame.left));
	put16(v, uint16_t(s.info.rcFrame.top));
	put16(v, uint16_t(s.info.rcFrame.right));
	put16(v, uint16_t(s.info.rcFrame.bottom));
	fourcc(v, "strf");
	put32(v, uint32_t(s.format.size()));
	v.insert(v.end(), s.format.begin(), s.format.end());
	if (s.format.size() & 1)
		v.push_back(0);
	fourcc(v, "LIST");
	s.moviSizeAt = long(v.size());
	put32(v, 0);
	s.moviAt = long(v.size());
	fourcc(v, "movi");
	s.headerWritten = true;
	return write(f, v);
}

bool finish(IAVIStream &s)
{
	IAVIFile &f = *s.owner;
	if (!s.headerWritten && !writeHeader(s))
		return false;
	if (std::fseek(f.file, 0, SEEK_END) != 0)
		return f.failed = true, false;
	const long moviEnd = std::ftell(f.file);
	// idx1, an entry at a time (nothing allocated).
	uint8_t b[16];
	std::memcpy(b, "idx1", 4);
	le32(b + 4, uint32_t(16 * s.index.size()));
	if (!write(f, b, 8))
		return false;
	for (const IAVIStream::Entry &e : s.index)
	{
		std::memcpy(b, "00db", 4);
		le32(b + 4, AVIIF_KEYFRAME);
		le32(b + 8, e.offset);
		le32(b + 12, e.size);
		if (!write(f, b, sizeof(b)))
			return false;
	}
	const long end = std::ftell(f.file);
	const uint32_t frames = uint32_t(s.index.size());
	return patch32(f, s.riffSizeAt, uint32_t(end - 8)) && patch32(f, s.moviSizeAt, uint32_t(moviEnd - s.moviAt))
		&& patch32(f, s.avihAt + 16, frames) && patch32(f, s.avihAt + 28, s.largest) && patch32(f, s.strhAt + 32, frames)
		&& patch32(f, s.strhAt + 36, s.largest);
}

/// Closes F and frees it and its stream (its last reference is gone).
void destroy(IAVIFile *f)
{
	if (IAVIStream *s = f->stream)
	{
		try
		{
			if (!s->format.empty() || s->headerWritten)
				finish(*s);
		}
		catch (const std::bad_alloc &)
		{
			f->failed = true;	// the headers could not be made: unfinished
		}
		delete s;
	}
	std::fclose(f->file);
	delete f;
}

ULONG releaseFile(IAVIFile *f)
{
	if (--f->refs > 0)
		return f->refs;
	destroy(f);
	return 0;
}

} // namespace

void AVIFileInit()
{
	++g_initCount;
}

void AVIFileExit()
{
	if (g_initCount > 0)
		--g_initCount;
}

HRESULT AVIFileOpenA(PAVIFILE *file, LPCSTR fileName, UINT mode, void *)
{
	if (!file)
		return AVIERR_BADPARAM;
	*file = nullptr;
	if (!fileName)
		return AVIERR_BADPARAM;
	if ((mode & (OF_WRITE | OF_CREATE)) != (OF_WRITE | OF_CREATE))
		return AVIERR_UNSUPPORTED;
	IAVIFile *f = new (std::nothrow) IAVIFile;
	if (!f)
		return AVIERR_MEMORY;
	f->file = createNew(fileName);
	if (!f->file)
	{
		delete f;
		return AVIERR_FILEOPEN;
	}
	*file = f;
	return AVIERR_OK;
}

HRESULT AVIFileCreateStreamA(PAVIFILE file, PAVISTREAM *stream, AVISTREAMINFOA *info)
{
	if (!stream)
		return AVIERR_BADPARAM;
	*stream = nullptr;
	if (!file || !info)
		return AVIERR_BADPARAM;
	if (file->stream || info->fccType != streamtypeVIDEO)
		return AVIERR_UNSUPPORTED;
	IAVIStream *s = new (std::nothrow) IAVIStream;
	if (!s)
		return AVIERR_MEMORY;
	s->owner = file;
	s->info = *info;
	file->stream = s;
	++file->refs;	// the stream's
	*stream = s;
	return AVIERR_OK;
}

HRESULT AVIStreamSetFormat(PAVISTREAM stream, LONG position, void *format, LONG formatSize)
{
	if (!stream || stream->released || !format || formatSize <= 0 || formatSize > (1 << 20) || position != 0)
		return AVIERR_BADPARAM;
	if (stream->headerWritten)
		return AVIERR_UNSUPPORTED;	// a format change after frames
	const uint8_t *p = static_cast<const uint8_t *>(format);
	try
	{
		std::vector<uint8_t> copy(p, p + formatSize);
		stream->format.swap(copy);
	}
	catch (const std::bad_alloc &)
	{
		return AVIERR_MEMORY;	// the old format kept
	}
	return AVIERR_OK;
}

HRESULT AVIStreamWrite(PAVISTREAM stream, LONG start, LONG samples, void *buffer, LONG bufferSize, DWORD,
	LONG *samplesWritten, LONG *bytesWritten)
{
	if (samplesWritten)
		*samplesWritten = 0;
	if (bytesWritten)
		*bytesWritten = 0;
	if (!stream || stream->released || stream->format.empty() || !buffer || bufferSize < 0 || samples != 1
		|| start != LONG(stream->index.size()))
		return AVIERR_BADPARAM;
	IAVIFile &f = *stream->owner;
	// What may allocate comes before anything of this frame is written: the
	// headers (built whole, then written) and room for the frame's index
	// entry.
	try
	{
		if (stream->index.size() == stream->index.capacity())
			stream->index.reserve(stream->index.empty() ? 16 : 2 * stream->index.size());
		if (!stream->headerWritten && !writeHeader(*stream))
			return AVIERR_FILEWRITE;
	}
	catch (const std::bad_alloc &)
	{
		return AVIERR_MEMORY;
	}
	catch (const std::length_error &)
	{
		return AVIERR_MEMORY;
	}
	if (std::fseek(f.file, 0, SEEK_END) != 0)
		return AVIERR_FILEWRITE;
	const long at = std::ftell(f.file);
	// The chunk, and the index with its entry, within RIFF's 32-bit sizes.
	const uint64_t chunk = 8 + uint64_t(bufferSize) + (bufferSize & 1);
	if (at < 0 || uint64_t(at) + chunk + 8 + 16 * (uint64_t(stream->index.size()) + 1) > g_sizeLimit)
		return AVIERR_FILEWRITE;
	uint8_t head[8];
	std::memcpy(head, "00db", 4);
	le32(head + 4, uint32_t(bufferSize));
	const uint8_t pad = 0;
	if (!write(f, head, sizeof(head)) || !write(f, buffer, size_t(bufferSize)) || ((bufferSize & 1) && !write(f, &pad, 1)))
		return AVIERR_FILEWRITE;
	stream->index.push_back(IAVIStream::Entry{ uint32_t(at - stream->moviAt), uint32_t(bufferSize) });
	if (uint32_t(bufferSize) > stream->largest)
		stream->largest = uint32_t(bufferSize);
	if (samplesWritten)
		*samplesWritten = 1;
	if (bytesWritten)
		*bytesWritten = bufferSize;
	return AVIERR_OK;
}

ULONG AVIStreamRelease(PAVISTREAM stream)
{
	if (!stream || stream->refs == 0)
		return 0;
	if (--stream->refs > 0)
		return stream->refs;
	// The file finishes the stream when its own last reference goes.
	stream->released = true;
	releaseFile(stream->owner);
	return 0;
}

ULONG AVIFileRelease(PAVIFILE file)
{
	return file ? releaseFile(file) : 0;
}

uint64_t d3d8shim::setAviSizeLimit(uint64_t bytes)
{
	const uint64_t old = g_sizeLimit;
	g_sizeLimit = bytes < 0xffffffffu ? bytes : 0xffffffffu;
	return old;
}
