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

// The OpenAL Soft platform layer's sound file decoders (OpenALAudioFile.h).
#include "Precompiled/PreRTSPortable.h"

#include "OpenALDevice/OpenALAudioFile.h"

#include "Common/FileSystem.h"
#include "Common/file.h"

#include <mpg123.h>

#include <cstring>
#include <mutex>

//-------------------------------------------------------------------------------------------------
OpenALMemorySource::OpenALMemorySource(const void *data, Int size) :
	m_data(static_cast<const unsigned char *>(data)), m_size(size < 0 ? 0 : size), m_position(0)
{
}

Int OpenALMemorySource::read(void *buffer, Int bytes)
{
	if (bytes <= 0)
		return 0;
	const Int count = MIN(bytes, m_size - m_position);
	if (count <= 0)
		return 0;
	memcpy(buffer, m_data + m_position, count);
	m_position += count;
	return count;
}

void OpenALMemorySource::setData(const void *data, Int size)
{
	m_data = static_cast<const unsigned char *>(data);
	m_size = size < 0 ? 0 : size;
	m_position = 0;
}

Bool OpenALMemorySource::seek(Int position)
{
	if (position < 0 || position > m_size)
		return FALSE;
	m_position = position;
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
OpenALBufferSource::OpenALBufferSource(std::vector<unsigned char> &bytes) : OpenALMemorySource(nullptr, 0)
{
	m_bytes.swap(bytes);
	setData(m_bytes.data(), Int(m_bytes.size()));
}

//-------------------------------------------------------------------------------------------------
OpenALFileSource::OpenALFileSource(File *file) : m_file(file), m_size(file ? file->size() : 0), m_position(0)
{
	if (m_size < 0)
		m_size = 0;
}

OpenALFileSource::~OpenALFileSource()
{
	if (m_file)
		m_file->close();
}

Int OpenALFileSource::read(void *buffer, Int bytes)
{
	if (m_file == nullptr || bytes <= 0)
		return 0;
	const Int count = MIN(bytes, m_size - m_position);
	if (count <= 0)
		return 0;
	const Int got = m_file->read(buffer, count);
	if (got < 0)
		return -1;
	m_position += got;
	return got;
}

Bool OpenALFileSource::seek(Int position)
{
	if (m_file == nullptr || position < 0 || position > m_size)
		return FALSE;
	if (m_file->seek(position, File::START) != position)
		return FALSE;
	m_position = position;
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
namespace {

UnsignedInt readLE32(const unsigned char *p)
{
	return UnsignedInt(p[0]) | (UnsignedInt(p[1]) << 8) | (UnsignedInt(p[2]) << 16) | (UnsignedInt(p[3]) << 24);
}

UnsignedShort readLE16(const unsigned char *p)
{
	return UnsignedShort(p[0] | (p[1] << 8));
}

// The IMA ADPCM tables (the Interactive Multimedia Association's reference).
const Short kImaStep[89] =
{
	7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
	50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
	337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
	2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
	15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};
const Int kImaIndex[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 };

struct ImaChannel
{
	Int predictor;
	Int index;

	Short decode(Int nibble)
	{
		const Int step = kImaStep[index];
		Int diff = step >> 3;
		if (nibble & 1)
			diff += step >> 2;
		if (nibble & 2)
			diff += step >> 1;
		if (nibble & 4)
			diff += step;
		predictor += (nibble & 8) ? -diff : diff;
		if (predictor > 32767)
			predictor = 32767;
		else if (predictor < -32768)
			predictor = -32768;
		index += kImaIndex[nibble];
		if (index < 0)
			index = 0;
		else if (index > 88)
			index = 88;
		return Short(predictor);
	}
};

enum
{
	WAVE_PCM = 0x0001,
	WAVE_IMA_ADPCM = 0x0011,
	WAVE_EXTENSIBLE = 0xFFFE
};

// RIFF WAVE: PCM (8, 16 bits) and IMA ADPCM, mono or stereo.
class WaveDecoder : public OpenALAudioDecoder
{
public:
	// TOTALFRAMES: what createWave computed (and checked) from the chunks.
	WaveDecoder(OpenALAudioSource *source, Format format, Int channels, Int rate, Int bits, Int blockAlign,
		Int framesPerBlock, Int dataStart, Int dataBytes, Int totalFrames, UnsignedInt avgBytesPerSec) :
		OpenALAudioDecoder(source, format), m_bits(bits), m_blockAlign(blockAlign), m_framesPerBlock(framesPerBlock),
		m_dataStart(dataStart), m_dataBytes(dataBytes), m_avgBytesPerSec(avgBytesPerSec), m_totalFrames(totalFrames),
		m_frame(0), m_blockFrame(0), m_blockFrames(0)
	{
		m_channels = channels;
		m_rate = rate;
		if (format == FORMAT_IMA_ADPCM)
		{
			m_block.resize(size_t(blockAlign));
			m_decoded.resize(size_t(framesPerBlock) * size_t(channels));
		}
		m_source->seek(m_dataStart);
	}

	virtual Int getTotalFrames() override { return m_totalFrames; }

	virtual Int getMilesLengthMS() override
	{
		return OpenALRoundedQuotient(Int64(m_dataBytes) * 1000, Int64(m_avgBytesPerSec));
	}

	virtual Bool rewind() override
	{
		m_frame = 0;
		m_blockFrame = 0;
		m_blockFrames = 0;
		return m_source->seek(m_dataStart);
	}

	virtual Int read(Short *out, Int frames) override
	{
		if (frames <= 0)
			return 0;
		frames = MIN(frames, m_totalFrames - m_frame);
		if (frames <= 0)
			return 0;
		Int done = m_format == FORMAT_PCM ? readPcm(out, frames) : readAdpcm(out, frames);
		if (done > 0)
			m_frame += done;
		return done;
	}

private:
	Int readPcm(Short *out, Int frames)
	{
		// At most a bounded piece per call (the contract allows fewer frames).
		frames = MIN(frames, Int(PCM_READ_FRAMES));
		const Int bytesPerSample = m_bits / 8;
		const Int samples = frames * m_channels;
		m_raw.resize(size_t(samples) * bytesPerSample);
		Int got = 0;
		while (got < Int(m_raw.size()))
		{
			const Int n = m_source->read(&m_raw[got], Int(m_raw.size()) - got);
			if (n < 0)
				return -1;
			if (n == 0)
				break;
			got += n;
		}
		const Int whole = got / (bytesPerSample * m_channels);
		const unsigned char *p = m_raw.data();
		for (Int i = 0; i < whole * m_channels; ++i)
		{
			if (bytesPerSample == 2)
				out[i] = Short(readLE16(p + 2 * i));
			else
				out[i] = Short((Int(p[i]) - 128) << 8);
		}
		return whole;
	}

	Int readAdpcm(Short *out, Int frames)
	{
		Int done = 0;
		while (done < frames)
		{
			if (m_blockFrame == m_blockFrames)
			{
				Int got = 0;
				while (got < m_blockAlign)
				{
					const Int n = m_source->read(&m_block[got], m_blockAlign - got);
					if (n < 0)
						return -1;
					if (n == 0)
						break;
					got += n;
				}
				if (got < 4 * m_channels)
					break;
				m_blockFrames = OpenALDecodeImaAdpcmBlock(m_block.data(), got, m_channels, m_decoded.data(), m_framesPerBlock);
				m_blockFrame = 0;
				if (m_blockFrames <= 0)
					return -1;
			}
			const Int n = MIN(frames - done, m_blockFrames - m_blockFrame);
			memcpy(out + done * m_channels, &m_decoded[size_t(m_blockFrame) * m_channels], size_t(n) * m_channels * sizeof(Short));
			m_blockFrame += n;
			done += n;
		}
		return done;
	}

	enum { PCM_READ_FRAMES = 65536 };
	Int m_bits;
	Int m_blockAlign;
	Int m_framesPerBlock;
	Int m_dataStart;
	Int m_dataBytes;
	UnsignedInt m_avgBytesPerSec;	///< the fmt chunk's, as written (Miles' length uses it)
	Int m_totalFrames;
	Int m_frame;
	std::vector<unsigned char> m_raw;
	std::vector<unsigned char> m_block;
	std::vector<Short> m_decoded;
	Int m_blockFrame;
	Int m_blockFrames;
};

// The supported sizes: files up to 2 GiB (the engine's File sizes are Int),
// at most 2^31 - 1 frames. Chunk sizes and positions are computed in 64 bits;
// a chunk running past the end of the file makes the file malformed (not
// clamped to what is there).
OpenALAudioDecoder *createWave(OpenALAudioSource *source, const char **why)
{
	unsigned char header[12];
	if (!source->seek(0) || source->read(header, 12) != 12 || memcmp(header, "RIFF", 4) != 0 || memcmp(header + 8, "WAVE", 4) != 0)
	{
		*why = "not a RIFF WAVE file";
		return nullptr;
	}
	Int format = -1, channels = 0, rate = 0, bits = 0, blockAlign = 0, framesPerBlock = 0;
	UnsignedInt avgBytesPerSec = 0;
	Int64 dataStart = -1, dataBytes = 0, factFrames = 0;
	Int64 pos = 12;
	const Int64 size = source->size();
	while (pos + 8 <= size)
	{
		unsigned char chunk[8];
		if (!source->seek(Int(pos)) || source->read(chunk, 8) != 8)
		{
			*why = "a chunk header cannot be read";
			return nullptr;
		}
		const Int64 chunkBytes = Int64(readLE32(chunk + 4));
		if (chunkBytes > size - pos - 8)
		{
			*why = "a chunk runs past the end of the file";
			return nullptr;
		}
		if (memcmp(chunk, "fmt ", 4) == 0)
		{
			unsigned char fmt[40];
			memset(fmt, 0, sizeof(fmt));
			const Int n = Int(MIN(chunkBytes, Int64(sizeof(fmt))));
			if (n < 16 || source->read(fmt, n) != n)
			{
				*why = "a short fmt chunk";
				return nullptr;
			}
			format = readLE16(fmt);
			channels = readLE16(fmt + 2);
			rate = Int(MIN(readLE32(fmt + 4), 0x7FFFFFFFu));
			avgBytesPerSec = readLE32(fmt + 8);
			blockAlign = readLE16(fmt + 12);
			bits = readLE16(fmt + 14);
			if (format == WAVE_EXTENSIBLE && n >= 40)
				format = readLE16(fmt + 24);	// the subformat GUID's first two bytes
			if (format == WAVE_IMA_ADPCM && n >= 20)
				framesPerBlock = readLE16(fmt + 18);
		}
		else if (memcmp(chunk, "fact", 4) == 0 && chunkBytes >= 4)
		{
			unsigned char fact[4];
			if (source->read(fact, 4) != 4)
			{
				*why = "a short fact chunk";
				return nullptr;
			}
			factFrames = Int64(readLE32(fact));
		}
		else if (memcmp(chunk, "data", 4) == 0)
		{
			dataStart = pos + 8;
			dataBytes = chunkBytes;
			break;
		}
		pos += 8 + chunkBytes + (chunkBytes & 1);
	}
	if (format < 0 || dataStart < 0)
	{
		*why = "no fmt or data chunk";
		return nullptr;
	}
	if (channels < 1 || channels > 2 || rate <= 0 || rate > 384000 || blockAlign <= 0)
	{
		*why = "unsupported channel count or rate";
		return nullptr;
	}
	OpenALAudioDecoder::Format decoderFormat;
	Int64 totalFrames;
	if (format == WAVE_PCM)
	{
		if ((bits != 8 && bits != 16) || blockAlign != channels * bits / 8)
		{
			*why = "unsupported PCM sample size";
			return nullptr;
		}
		decoderFormat = OpenALAudioDecoder::FORMAT_PCM;
		framesPerBlock = 1;
		totalFrames = dataBytes / blockAlign;
	}
	else if (format == WAVE_IMA_ADPCM)
	{
		if (bits != 4 || blockAlign < 4 * channels)
		{
			*why = "inconsistent IMA ADPCM block layout";
			return nullptr;
		}
		const Int computed = 1 + ((blockAlign - 4 * channels) * 2) / channels;
		if (framesPerBlock != 0 && framesPerBlock != computed)
		{
			*why = "inconsistent IMA ADPCM block layout";
			return nullptr;
		}
		decoderFormat = OpenALAudioDecoder::FORMAT_IMA_ADPCM;
		framesPerBlock = computed;
		// Whole blocks, then what the last, short block holds; the fact chunk's
		// count when it is shorter (the encoder's padding of the last block is
		// not sound).
		const Int64 rest = dataBytes % blockAlign;
		totalFrames = (dataBytes / blockAlign) * framesPerBlock;
		if (rest >= 4 * channels)
			totalFrames += 1 + ((rest - 4 * channels) * 2) / channels;
		if (factFrames > 0 && factFrames < totalFrames)
			totalFrames = factFrames;
	}
	else
	{
		*why = "unsupported WAVE encoding (neither PCM nor IMA ADPCM)";
		return nullptr;
	}
	if (totalFrames > 0x7FFFFFFF)
	{
		*why = "more frames than supported (2^31 - 1)";
		return nullptr;
	}
	return NEW WaveDecoder(source, decoderFormat, channels, rate, bits, blockAlign, framesPerBlock, Int(dataStart),
		Int(dataBytes), Int(totalFrames), avgBytesPerSec);
}

//-------------------------------------------------------------------------------------------------
// MPEG audio through libmpg123, reading the source through its handle I/O.
#if MPG123_API_VERSION >= 48
int mpgRead(void *handle, void *buffer, size_t bytes, size_t *got)
{
	const Int n = static_cast<OpenALAudioSource *>(handle)->read(buffer, Int(MIN(bytes, size_t(0x40000000))));
	*got = n > 0 ? size_t(n) : 0;
	return n < 0 ? -1 : 0;
}

int64_t mpgSeek(void *handle, int64_t offset, int whence)
#else
mpg123_ssize_t mpgRead(void *handle, void *buffer, size_t bytes)
{
	return static_cast<OpenALAudioSource *>(handle)->read(buffer, Int(MIN(bytes, size_t(0x40000000))));
}

off_t mpgSeek(void *handle, off_t offset, int whence)
#endif
{
	OpenALAudioSource *source = static_cast<OpenALAudioSource *>(handle);
	int64_t target = offset;
	if (whence == SEEK_CUR)
		target += source->position();
	else if (whence == SEEK_END)
		target += source->size();
	if (target < 0 || target > source->size() || !source->seek(Int(target)))
		return -1;
	return target;
}

class Mp3Decoder : public OpenALAudioDecoder
{
public:
	Mp3Decoder(OpenALAudioSource *source) :
		OpenALAudioDecoder(source, FORMAT_MP3), m_handle(nullptr), m_totalFrames(-2), m_bitrateKbps(0)
	{
	}

	virtual ~Mp3Decoder() override
	{
		if (m_handle)
		{
			mpg123_close(m_handle);
			mpg123_delete(m_handle);
		}
	}

	Bool open(const char **why)
	{
		static std::once_flag once;
		std::call_once(once, [] { mpg123_init(); });
		int error = MPG123_OK;
		m_handle = mpg123_new(nullptr, &error);
		if (m_handle == nullptr)
		{
			*why = "libmpg123 has no decoder";
			return FALSE;
		}
		// Quiet (no messages on stderr), and always 16-bit signed output.
		mpg123_param2(m_handle, MPG123_ADD_FLAGS, MPG123_QUIET, 0.0);
		mpg123_format_none(m_handle);
		const long *rates = nullptr;
		size_t count = 0;
		mpg123_rates(&rates, &count);
		for (size_t i = 0; i < count; ++i)
			mpg123_format(m_handle, rates[i], MPG123_MONO | MPG123_STEREO, MPG123_ENC_SIGNED_16);
#if MPG123_API_VERSION >= 48
		if (mpg123_reader64(m_handle, mpgRead, mpgSeek, nullptr) != MPG123_OK)
#else
		if (mpg123_replace_reader_handle(m_handle, mpgRead, mpgSeek, nullptr) != MPG123_OK)
#endif
		{
			*why = "libmpg123 refuses the reader";
			return FALSE;
		}
		m_source->seek(0);
		if (mpg123_open_handle(m_handle, m_source) != MPG123_OK)
		{
			*why = "libmpg123 cannot open the stream";
			return FALSE;
		}
		long rate = 0;
		int channels = 0, encoding = 0;
		if (mpg123_getformat(m_handle, &rate, &channels, &encoding) != MPG123_OK || channels < 1 || channels > 2
			|| encoding != MPG123_ENC_SIGNED_16 || rate <= 0)
		{
			*why = "no MPEG audio frame";
			return FALSE;
		}
		m_rate = Int(rate);
		m_channels = channels;
		// The first frame's bit rate (Miles' length: the file's bytes over it).
		mpg123_frameinfo2 info;
		if (mpg123_info2(m_handle, &info) == MPG123_OK)
			m_bitrateKbps = info.bitrate;
		return TRUE;
	}

	virtual Int getMilesLengthMS() override
	{
		return OpenALRoundedQuotient(Int64(m_source->size()) * 8, Int64(m_bitrateKbps));
	}

	virtual Int getTotalFrames() override
	{
		if (m_totalFrames == -2)
		{
			// The decode position is kept (mpg123_scan seeks back).
			m_totalFrames = -1;
			if (mpg123_scan(m_handle) == MPG123_OK)
			{
#if MPG123_API_VERSION >= 48
				const int64_t length = mpg123_length64(m_handle);
#else
				const off_t length = mpg123_length(m_handle);
#endif
				if (length >= 0 && length <= 0x7FFFFFFF)
					m_totalFrames = Int(length);
			}
		}
		return m_totalFrames;
	}

	virtual Int read(Short *out, Int frames) override
	{
		if (frames <= 0)
			return 0;
		const size_t frameBytes = size_t(m_channels) * sizeof(Short);
		size_t total = 0;
		const size_t want = size_t(frames) * frameBytes;
		while (total < want)
		{
			size_t done = 0;
			const int result = mpg123_read(m_handle, reinterpret_cast<unsigned char *>(out) + total, want - total, &done);
			total += done;
			if (result == MPG123_DONE)
				break;
			if (result == MPG123_NEW_FORMAT)
			{
				long rate = 0;
				int channels = 0, encoding = 0;
				mpg123_getformat(m_handle, &rate, &channels, &encoding);
				if (channels != m_channels || rate != m_rate)
					return total ? Int(total / frameBytes) : -1;	// a format change mid-stream is not supported
				continue;
			}
			if (result != MPG123_OK)
				return total ? Int(total / frameBytes) : -1;
		}
		return Int(total / frameBytes);
	}

	virtual Bool rewind() override
	{
#if MPG123_API_VERSION >= 48
		return mpg123_seek64(m_handle, 0, SEEK_SET) == 0;
#else
		return mpg123_seek(m_handle, 0, SEEK_SET) == 0;
#endif
	}

private:
	mpg123_handle *m_handle;
	Int m_totalFrames;	///< -2 not asked yet, -1 unknown
	Int m_bitrateKbps;	///< the first frame's, 0 if unknown (free format)
};

Bool looksLikeMpeg(OpenALAudioSource *source)
{
	unsigned char head[4];
	if (!source->seek(0) || source->read(head, 4) != 4)
		return FALSE;
	if (memcmp(head, "ID3", 3) == 0)
		return TRUE;
	// An MPEG audio frame header: 11 sync bits, a valid version and layer.
	return head[0] == 0xFF && (head[1] & 0xE0) == 0xE0 && ((head[1] >> 3) & 3) != 1 && ((head[1] >> 1) & 3) != 0;
}

} // namespace

//-------------------------------------------------------------------------------------------------
Int OpenALRoundedQuotient(Int64 numerator, Int64 denominator)
{
	if (denominator <= 0 || numerator < 0)
		return -1;
	Int64 quotient = numerator / denominator;
	const Int64 twice = (numerator % denominator) * 2;
	if (twice > denominator || (twice == denominator && (quotient & 1)))
		++quotient;
	return quotient > 0x7FFFFFFF ? -1 : Int(quotient);
}

//-------------------------------------------------------------------------------------------------
Int OpenALDecodeImaAdpcmBlock(const unsigned char *block, Int blockBytes, Int channels, Short *out, Int frames)
{
	if (channels < 1 || channels > 2 || blockBytes < 4 * channels || frames <= 0)
		return 0;
	ImaChannel state[2];
	for (Int c = 0; c < channels; ++c)
	{
		state[c].predictor = Short(readLE16(block + 4 * c));
		state[c].index = block[4 * c + 2];
		if (state[c].index > 88)
			state[c].index = 88;
		out[c] = Short(state[c].predictor);
	}
	Int produced = 1;
	const unsigned char *data = block + 4 * channels;
	const Int dataBytes = blockBytes - 4 * channels;
	if (channels == 1)
	{
		for (Int i = 0; i < dataBytes && produced < frames; ++i)
		{
			out[produced++] = state[0].decode(data[i] & 0x0F);
			if (produced < frames)
				out[produced++] = state[0].decode(data[i] >> 4);
		}
		return produced;
	}
	// Stereo: 4 bytes (8 samples) of the left channel, then 4 of the right, repeated.
	for (Int group = 0; group + 8 <= dataBytes && produced < frames; group += 8)
	{
		const Int n = MIN(8, frames - produced);
		for (Int c = 0; c < 2; ++c)
		{
			for (Int i = 0; i < n; ++i)
			{
				const unsigned char byte = data[group + 4 * c + i / 2];
				out[(produced + i) * 2 + c] = state[c].decode((i & 1) ? (byte >> 4) : (byte & 0x0F));
			}
		}
		produced += n;
	}
	return produced;
}

//-------------------------------------------------------------------------------------------------
OpenALAudioDecoder::OpenALAudioDecoder(OpenALAudioSource *source, Format format) :
	m_source(source), m_format(format), m_channels(0), m_rate(0)
{
}

OpenALAudioDecoder::~OpenALAudioDecoder()
{
	delete m_source;
}

OpenALAudioDecoder *OpenALAudioDecoder::create(OpenALAudioSource *source, const char **why)
{
	const char *reason = nullptr;
	if (why == nullptr)
		why = &reason;
	*why = nullptr;
	if (source == nullptr)
	{
		*why = "no data";
		return nullptr;
	}
	if (looksLikeMpeg(source))
	{
		Mp3Decoder *mp3 = NEW Mp3Decoder(source);
		if (mp3->open(why))
			return mp3;
		delete mp3;
		return nullptr;
	}
	OpenALAudioDecoder *wave = createWave(source, why);
	if (wave == nullptr)
		delete source;
	return wave;
}

OpenALAudioDecoder *OpenALAudioDecoder::open(const char *filename, const char **why)
{
	File *file = (TheFileSystem && filename && *filename) ? TheFileSystem->openFile(filename, File::READ | File::BINARY | File::STREAMING) : nullptr;
	if (file == nullptr)
	{
		if (why)
			*why = "no such file";
		return nullptr;
	}
	return create(NEW OpenALFileSource(file), why);
}

OpenALAudioDecoder *OpenALAudioDecoder::openInMemory(const char *filename, Int maxBytes, const char **why)
{
	const char *reason = nullptr;
	if (why == nullptr)
		why = &reason;
	File *file = (TheFileSystem && filename && *filename) ? TheFileSystem->openFile(filename, File::READ | File::BINARY | File::STREAMING) : nullptr;
	if (file == nullptr)
	{
		*why = "no such file";
		return nullptr;
	}
	const Int size = file->size();
	if (size < 0 || size > maxBytes)
	{
		file->close();
		*why = "the file is larger than a stream may be";
		return nullptr;
	}
	std::vector<unsigned char> bytes(static_cast<size_t>(size));
	Int got = 0;
	while (got < size)
	{
		const Int n = file->read(&bytes[size_t(got)], size - got);
		if (n <= 0)
			break;
		got += n;
	}
	file->close();
	if (got != size)
	{
		*why = "the file cannot be read";
		return nullptr;
	}
	return create(NEW OpenALBufferSource(bytes), why);
}

Real OpenALAudioDecoder::getLengthMS()
{
	const Int frames = getTotalFrames();
	if (frames < 0 || m_rate <= 0)
		return 0.0f;
	return Real(double(frames) * 1000.0 / m_rate);
}

Bool OpenALAudioDecoder::readAll(std::vector<Short> &samples, Int64 maxBytes)
{
	const Int chunk = 16384;
	const size_t start = samples.size();
	for (;;)
	{
		const size_t at = samples.size();
		if (maxBytes >= 0 && Int64((at - start) * sizeof(Short)) > maxBytes)
			return FALSE;
		samples.resize(at + size_t(chunk) * m_channels);
		const Int got = read(&samples[at], chunk);
		samples.resize(at + size_t(got > 0 ? got : 0) * m_channels);
		if (got < 0)
			return FALSE;
		if (got == 0)
			return TRUE;
	}
}
