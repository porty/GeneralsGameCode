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

// The sound file decoders of the OpenAL Soft platform layer (native builds,
// RTS_BUILD_OPENAL_AUDIO): what Miles did for MilesAudioManager. The game's
// sound files are RIFF WAVE (16- or 8-bit PCM, or IMA ADPCM, which Miles
// decompressed with AIL_decompress_ADPCM) and its music MP3 (Miles' MP3 ASI
// codec). WAVE is decoded here; MP3 through libmpg123. Every decoder produces
// interleaved signed 16-bit samples in host byte order, mono or stereo.
//
// The bytes come from an OpenALAudioSource: the engine's File (TheFileSystem,
// so files inside the BIG archives) or memory.
#pragma once

#include "Lib/BaseType.h"

#include <vector>

class File;

// Random access bytes for a decoder.
class OpenALAudioSource
{
public:
	virtual ~OpenALAudioSource() {}
	// Up to BYTES bytes from the current position; returns the count, 0 at the end, -1 on error.
	virtual Int read(void *buffer, Int bytes) = 0;
	// To an absolute position; false if outside the source.
	virtual Bool seek(Int position) = 0;
	virtual Int position() const = 0;
	virtual Int size() const = 0;
};

// Over a buffer the caller keeps alive.
class OpenALMemorySource : public OpenALAudioSource
{
public:
	OpenALMemorySource(const void *data, Int size);
	virtual Int read(void *buffer, Int bytes) override;
	virtual Bool seek(Int position) override;
	virtual Int position() const override { return m_position; }
	virtual Int size() const override { return m_size; }

protected:
	void setData(const void *data, Int size);

private:
	const unsigned char *m_data;
	Int m_size;
	Int m_position;
};

// Over bytes it owns (a file read whole: a stream decoded on the refill thread
// reads no File).
class OpenALBufferSource : public OpenALMemorySource
{
public:
	explicit OpenALBufferSource(std::vector<unsigned char> &bytes);	///< takes BYTES' contents

private:
	std::vector<unsigned char> m_bytes;
};

// Over an engine File, which it closes.
class OpenALFileSource : public OpenALAudioSource
{
public:
	explicit OpenALFileSource(File *file);
	virtual ~OpenALFileSource() override;
	virtual Int read(void *buffer, Int bytes) override;
	virtual Bool seek(Int position) override;
	virtual Int position() const override { return m_position; }
	virtual Int size() const override { return m_size; }

private:
	File *m_file;
	Int m_size;
	Int m_position;
};

class OpenALAudioDecoder
{
public:
	enum Format
	{
		FORMAT_PCM,				///< WAVE_FORMAT_PCM (or EXTENSIBLE with a PCM subformat), 8 or 16 bits
		FORMAT_IMA_ADPCM,	///< WAVE_FORMAT_IMA_ADPCM (0x11), 4 bits
		FORMAT_MP3				///< MPEG audio (libmpg123)
	};

	// A decoder for SOURCE, which it takes over (deleted with the decoder, or here
	// when no decoder accepts it); null if the data is neither a supported WAVE
	// nor MPEG audio, or is malformed. WHY, when given, receives the reason.
	static OpenALAudioDecoder *create(OpenALAudioSource *source, const char **why = nullptr);
	// The same over a file of TheFileSystem (opened streaming); null if it cannot be opened.
	static OpenALAudioDecoder *open(const char *filename, const char **why = nullptr);
	// The same over the file read whole into memory now (null if it is larger
	// than MAXBYTES): the decoder then reads no File and may be used from
	// another thread.
	static OpenALAudioDecoder *openInMemory(const char *filename, Int maxBytes, const char **why = nullptr);

	virtual ~OpenALAudioDecoder();

	Format getFormat() const { return m_format; }
	Int getChannels() const { return m_channels; }
	Int getRate() const { return m_rate; }
	// The length in frames (samples per channel); for MP3 this scans the file
	// once (frame headers, no decoding) unless its header gives it. -1 if unknown.
	virtual Int getTotalFrames() = 0;
	// The decoded length (getTotalFrames) in milliseconds.
	Real getLengthMS();
	// The length Miles reported (AIL_stream_ms_position's total, which
	// MilesAudioManager::getFileLengthMS returns): whole milliseconds, by Miles'
	// rules, measured against the retail mss32.dll (Tests/Native/Reference/
	// miles_lengths): WAVE, the data chunk's bytes over the fmt chunk's average
	// bytes per second (not the decoded frames: for IMA ADPCM neither the fact
	// count nor the padded blocks); MP3, the file's bytes (tags included) over
	// the first frame's bit rate. Rounded to the nearest, ties to even (one
	// retail MP3 is an exact tie). -1 if the header gives no rate.
	virtual Int getMilesLengthMS() = 0;

	// Decodes up to FRAMES frames into OUT (FRAMES * channels samples); returns
	// the frames decoded, 0 at the end, -1 on an error.
	virtual Int read(Short *out, Int frames) = 0;
	// Back to the first frame.
	virtual Bool rewind() = 0;

	// The rest of the file, decoded (appended to SAMPLES); false on an error, or
	// once more than MAXBYTES bytes of samples were decoded (when not negative).
	Bool readAll(std::vector<Short> &samples, Int64 maxBytes = -1);

protected:
	OpenALAudioDecoder(OpenALAudioSource *source, Format format);

	OpenALAudioSource *m_source;
	Format m_format;
	Int m_channels;
	Int m_rate;
};

// NUMERATOR / DENOMINATOR rounded to the nearest integer, ties to even (x87's
// default rounding); -1 if DENOMINATOR is not positive. Exposed for the tests.
Int OpenALRoundedQuotient(Int64 numerator, Int64 denominator);

// IMA ADPCM, one block of a WAVE file: CHANNELS channel headers (predictor,
// step index) then 4-byte groups per channel, as AIL_decompress_ADPCM (and
// Windows' IMA ADPCM codec) decode it. Writes up to FRAMES frames to OUT and
// returns how many the block holds (at most FRAMES). Exposed for the tests.
Int OpenALDecodeImaAdpcmBlock(const unsigned char *block, Int blockBytes, Int channels, Short *out, Int frames);
