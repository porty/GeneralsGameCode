// The OpenAL Soft platform layer's audio manager and decoders
// (RTS_BUILD_OPENAL_AUDIO) over synthetic game data, without sound hardware:
//
// - the decoders: 16- and 8-bit PCM and IMA ADPCM WAVE files written here (the
//   ADPCM by an encoder in this file, whose own reconstruction the decoder must
//   reproduce sample for sample), and a small MP3 (Data/tone_440hz_22050_mono.mp3,
//   made with: ffmpeg -f lavfi -i sine=frequency=440:sample_rate=22050:duration=0.5
//   -ac 1 -codec:a libmp3lame -b:a 32k -fflags +bitexact -flags:a +bitexact
//   -map_metadata -1 -id3v2_version 0 -write_xing 1);
// - OpenALAudioManager as TheAudio, initialized from audio INI files, with its
//   sounds in a BIG archive, on an OpenAL Soft loopback device: the test mixes
//   the output itself (renderLoopback) frame by frame, between the manager's
//   updates, and measures what was played (levels per channel), next to the
//   sources' states and gains;
// - the same manager on a real device of OpenAL Soft's null backend
//   (ALSOFT_DRIVERS=null), where time passes for real;
// - (batch 42) the movies' sound output (MovieAudio.h): a movie channel on
//   the loopback device, fed and mixed sample for sample, its clock, gain,
//   flush and generations, a full FIFO, an underrun, its release and the
//   device closing under it; with --movie FILE (a retail Bink, RTS_HAVE_FFMPEG_VIDEO)
//   the native player's decoder feeding it: every frame shown at the sound's
//   time within one mixing step, the sound mixed as decoded; (batch 42b)
//   nothing mixed after the movie closes, nothing of its opening after the
//   wrap until the engine asks for a frame, and 300 restarts at random
//   moments taking each restart's sound from its first sample.
#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"

#include "Headless/headless_startup.h"

#include "Common/AudioAffect.h"
#include "Common/AudioEventRTS.h"
#include "Common/AudioHandleSpecialValues.h"
#include "Common/AudioSettings.h"
#include "Common/DynamicAudioEventInfo.h"
#include "Common/GlobalData.h"
#include "Common/SubsystemInterface.h"

#include "OpenALDevice/OpenALAudioFile.h"
#include "OpenALDevice/OpenALAudioManager.h"
#if defined(RTS_HAVE_FFMPEG_VIDEO)
#include "NativeVideoDevice/MoviePlayback.h"
#endif

#include <AL/al.h>
#include <memory>
#include <mutex>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <list>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

int s_failures = 0;

void check(bool ok, const char *what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		++s_failures;
}

void check(bool ok, const std::string &what)
{
	check(ok, what.c_str());
}

std::string fmtd(const char *format, ...) __attribute__((format(printf, 1, 2)));
std::string fmtd(const char *format, ...)
{
	char buf[1024];
	va_list args;
	va_start(args, format);
	std::vsnprintf(buf, sizeof(buf), format, args);
	va_end(args);
	return buf;
}

//-------------------------------------------------------------------------------------------------
// WAVE files.

void put16(std::string &s, unsigned v)
{
	s += char(v & 0xFF);
	s += char((v >> 8) & 0xFF);
}

void put32(std::string &s, unsigned v)
{
	put16(s, v & 0xFFFF);
	put16(s, v >> 16);
}

// A RIFF WAVE file: FORMAT, the fmt chunk's extra bytes, an optional fact chunk, the data.
std::string makeWave(unsigned format, unsigned channels, unsigned rate, unsigned bits, unsigned blockAlign,
	const std::string &fmtExtra, const std::string &data, int factFrames = -1, unsigned avgBytesPerSec = 0)
{
	std::string fmt;
	put16(fmt, format);
	put16(fmt, channels);
	put32(fmt, rate);
	put32(fmt, avgBytesPerSec ? avgBytesPerSec : rate * blockAlign);
	put16(fmt, blockAlign);
	put16(fmt, bits);
	fmt += fmtExtra;
	std::string body = "WAVE";
	body += "fmt ";
	put32(body, unsigned(fmt.size()));
	body += fmt;
	if (fmt.size() & 1)
		body += '\0';
	if (factFrames >= 0)
	{
		body += "fact";
		put32(body, 4);
		put32(body, unsigned(factFrames));
	}
	body += "data";
	put32(body, unsigned(data.size()));
	body += data;
	std::string file = "RIFF";
	put32(file, unsigned(body.size()));
	return file + body;
}

std::vector<short> sine(int frames, int channels, double hz, int rate, double amplitude = 12000.0)
{
	std::vector<short> s(size_t(frames) * channels);
	for (int i = 0; i < frames; ++i)
		for (int c = 0; c < channels; ++c)
			s[size_t(i) * channels + c] = short(amplitude * std::sin(2.0 * 3.14159265358979 * hz * (c + 1) * i / rate));
	return s;
}

std::string pcm16Wave(const std::vector<short> &samples, int channels, int rate)
{
	std::string data;
	for (short v : samples)
		put16(data, unsigned(static_cast<unsigned short>(v)));
	return makeWave(1, channels, rate, 16, 2 * channels, "", data);
}

// An IMA ADPCM encoder (the IMA reference algorithm, Microsoft's block layout),
// written independently of the decoder under test. RECONSTRUCTED receives what a
// correct decoder must produce: each block's header sample, then the encoder's
// own tracking of the predictor.
const int kStep[89] = { 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73,
	80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
	876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
	5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
	32767 };
const int kIndex[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 };

struct ImaEncoder
{
	int predictor = 0;
	int index = 0;

	int encode(int sample)
	{
		const int step = kStep[index];
		int diff = sample - predictor;
		int nibble = 0;
		if (diff < 0)
		{
			nibble = 8;
			diff = -diff;
		}
		int s = step;
		for (int mask = 4; mask; mask >>= 1)
		{
			if (diff >= s)
			{
				nibble |= mask;
				diff -= s;
			}
			s >>= 1;
		}
		// Track the decoder.
		int delta = step >> 3;
		if (nibble & 1) delta += step >> 2;
		if (nibble & 2) delta += step >> 1;
		if (nibble & 4) delta += step;
		predictor += (nibble & 8) ? -delta : delta;
		predictor = predictor > 32767 ? 32767 : predictor < -32768 ? -32768 : predictor;
		index += kIndex[nibble];
		index = index < 0 ? 0 : index > 88 ? 88 : index;
		return nibble;
	}
};

std::string adpcmWave(const std::vector<short> &samples, int channels, int rate, int blockAlign, std::vector<short> &reconstructed,
	bool withFact)
{
	const int framesPerBlock = (blockAlign - 4 * channels) * 2 / channels + 1;
	const int frames = int(samples.size()) / channels;
	std::string data;
	reconstructed.clear();
	ImaEncoder enc[2];
	for (int start = 0; start < frames; start += framesPerBlock)
	{
		const int n = std::min(framesPerBlock, frames - start);
		for (int c = 0; c < channels; ++c)
		{
			enc[c].predictor = samples[size_t(start) * channels + c];
			put16(data, unsigned(static_cast<unsigned short>(enc[c].predictor)));
			data += char(enc[c].index);
			data += '\0';
		}
		for (int c = 0; c < channels; ++c)
			reconstructed.push_back(short(enc[c].predictor));
		std::vector<short> recon(size_t(n > 0 ? n - 1 : 0) * channels);
		if (channels == 1)
		{
			for (int i = 1; i < n; i += 2)
			{
				int lo = enc[0].encode(samples[size_t(start + i)]);
				recon[size_t(i - 1)] = short(enc[0].predictor);
				int hi = 0;
				if (i + 1 < n)
				{
					hi = enc[0].encode(samples[size_t(start + i + 1)]);
					recon[size_t(i)] = short(enc[0].predictor);
				}
				data += char(lo | (hi << 4));
			}
		}
		else
		{
			// Groups of 8 frames: 4 bytes of the left channel, then 4 of the right (padded with silence).
			for (int g = 1; g < n; g += 8)
			{
				for (int c = 0; c < 2; ++c)
				{
					for (int b = 0; b < 4; ++b)
					{
						int nib[2] = { 0, 0 };
						for (int h = 0; h < 2; ++h)
						{
							const int i = g + 2 * b + h;
							const int value = i < n ? samples[size_t(start + i) * 2 + c] : enc[c].predictor;
							nib[h] = enc[c].encode(value);
							if (i < n)
								recon[size_t(i - 1) * 2 + c] = short(enc[c].predictor);
						}
						data += char(nib[0] | (nib[1] << 4));
					}
				}
			}
		}
		reconstructed.insert(reconstructed.end(), recon.begin(), recon.end());
	}
	std::string extra;
	put16(extra, 2);	// cbSize
	put16(extra, unsigned(framesPerBlock));
	// nAvgBytesPerSec as encoders write it (11100 for 22050 Hz mono in 512-byte blocks, as the retail files).
	return makeWave(0x11, channels, rate, 4, blockAlign, extra, data, withFact ? frames : -1,
		unsigned(rate) * blockAlign / framesPerBlock);
}

// A decoder reads its memory source until deleted: the files decoded here stay alive.
std::list<std::string> s_decodedFiles;

std::vector<short> decodeAll(const std::string &file, OpenALAudioDecoder **out = nullptr, const char **why = nullptr)
{
	std::vector<short> samples;
	s_decodedFiles.push_back(file);
	const std::string &kept = s_decodedFiles.back();
	OpenALAudioDecoder *d = OpenALAudioDecoder::create(NEW OpenALMemorySource(kept.data(), Int(kept.size())), why);
	if (d)
		d->readAll(samples);
	if (out)
		*out = d;
	else
		delete d;
	return samples;
}

// A file of SIZE bytes that starts with HEAD and is zeros after it, without
// storing them (WAVE headers of files larger than memory).
class VirtualSource : public OpenALAudioSource
{
public:
	VirtualSource(const std::string &head, Int size) : m_head(head), m_size(size), m_position(0) {}
	virtual Int read(void *buffer, Int bytes) override
	{
		if (bytes <= 0 || m_position >= m_size)
			return 0;
		const Int count = bytes < m_size - m_position ? bytes : m_size - m_position;
		unsigned char *out = static_cast<unsigned char *>(buffer);
		for (Int i = 0; i < count; ++i)
		{
			const Int at = m_position + i;
			out[i] = at < Int(m_head.size()) ? static_cast<unsigned char>(m_head[size_t(at)]) : 0;
		}
		m_position += count;
		return count;
	}
	virtual Bool seek(Int position) override
	{
		if (position < 0 || position > m_size)
			return FALSE;
		m_position = position;
		return TRUE;
	}
	virtual Int position() const override { return m_position; }
	virtual Int size() const override { return m_size; }

private:
	std::string m_head;
	Int m_size;
	Int m_position;
};

// A WAVE header (RIFF, fmt, optional fact, then the data chunk's header claiming DATABYTES).
std::string waveHeader(unsigned format, unsigned channels, unsigned rate, unsigned bits, unsigned blockAlign,
	const std::string &fmtExtra, unsigned dataBytes, const std::string &before = std::string())
{
	std::string w = makeWave(format, channels, rate, bits, blockAlign, fmtExtra, std::string());
	w.resize(w.size() - 4);	// the data chunk's size
	put32(w, dataBytes);
	if (!before.empty())
		w.insert(w.find("data"), before);
	return w;
}

// Crafted files: sizes past what Int arithmetic holds, chunks past the end.
void testMalformedSizes(const std::string &mp3)
{
	const char *why = nullptr;
	// IMA ADPCM, 1.5 GiB of data: 3.2e9 frames do not fit the decoder's frame
	// counts (and whole blocks * frames per block overflowed an Int).
	std::string extra;
	put16(extra, 2);
	put16(extra, 1017);
	const Int huge = 0x60000000;
	OpenALAudioDecoder *d = OpenALAudioDecoder::create(
		new VirtualSource(waveHeader(0x11, 1, 22050, 4, 512, extra, unsigned(huge - 60)), huge), &why);
	std::printf("1.5 GiB IMA ADPCM: %s (%s)\n", d ? "accepted" : "refused", why ? why : "");
	check(d == nullptr && why != nullptr, "a 1.5 GiB IMA ADPCM file is refused (more frames than supported)");
	delete d;
	// A chunk before the data ending at the largest Int: its pad byte must not overflow the walk.
	std::string junk = "JUNK";
	put32(junk, unsigned(0x7FFFFFFF - 36 - 8));
	d = OpenALAudioDecoder::create(new VirtualSource(waveHeader(1, 1, 22050, 16, 2, "", 0, junk), 0x7FFFFFFF), &why);
	check(d == nullptr && why != nullptr, "an odd chunk ending at the largest file size: no overflow, refused (no data)");
	delete d;
	// A data chunk claiming more than the file has: refused, not clamped.
	std::string truncated = pcm16Wave(sine(1000, 1, 440.0, 22050), 1, 22050);
	truncated.resize(truncated.size() - 100);
	decodeAll(truncated, &d, &why);
	check(d == nullptr && why && std::strstr(why, "past the end"), "a data chunk past the end of the file is refused");
	delete d;
	// A chunk before the data claiming more than the file has.
	std::string pastEnd = "LIST";
	put32(pastEnd, 0x7FFFFF00u);
	decodeAll(waveHeader(1, 1, 22050, 16, 2, "", 0, pastEnd), &d, &why);
	check(d == nullptr && why != nullptr, "a chunk past the end of the file is refused");
	delete d;
	// A decoder asked for a negative number of frames reads none.
	decodeAll(mp3, &d);
	std::vector<Short> out(64);
	check(d && d->rewind() && d->read(out.data(), -1) <= 0 && d->read(out.data(), 0) == 0, "MP3: read of -1 or 0 frames reads nothing");
	delete d;
	decodeAll(pcm16Wave(sine(100, 1, 440.0, 22050), 1, 22050), &d);
	check(d && d->rewind() && d->read(out.data(), -1) <= 0, "WAVE: read of -1 frames reads nothing");
	delete d;
}

// Mutated files through every decoder entry point (a deterministic fuzz; the
// sanitizer builds turn any out-of-bounds access, overflow or leak into a
// failure). ITERATIONS from NATIVE_OPENAL_FUZZ_ITERATIONS, default 60000.
void testMutations(const std::string &mp3)
{
	int iterations = 60000;
	if (const char *env = std::getenv("NATIVE_OPENAL_FUZZ_ITERATIONS"))
		iterations = std::atoi(env);
	std::vector<short> unused;
	std::string extra;
	put16(extra, 2);
	put16(extra, 249);
	const std::string seeds[] = {
		pcm16Wave(sine(300, 1, 440.0, 22050), 1, 22050),
		makeWave(1, 2, 11025, 8, 2, "", std::string(256, '\x80')),
		adpcmWave(sine(700, 1, 300.0, 22050), 1, 22050, 128, unused, true),
		adpcmWave(sine(500, 2, 300.0, 22050), 2, 22050, 256, unused, false),
		mp3,
	};
	const unsigned interesting[] = { 0u, 1u, 2u, 3u, 4u, 0x7Fu, 0x80u, 0xFFu, 0x7FFFu, 0xFFFFu, 0x7FFFFFFFu, 0x80000000u,
		0xFFFFFFFFu, 0xFFFFFFF0u, 0x10000u };
	unsigned long long state = 0x9E3779B97F4A7C15ull;
	auto next = [&state]() {
		state ^= state << 13;
		state ^= state >> 7;
		state ^= state << 17;
		return unsigned(state >> 11);
	};
	int accepted = 0, decodedFrames = 0;
	std::vector<Short> samples, piece(4096);
	for (int i = 0; i < iterations; ++i)
	{
		// The MP3 seed one time in eight (libmpg123 is slower).
		const size_t which = (i % 8 == 7) ? 4 : size_t(next() % 4);
		std::string file = seeds[which];
		const int mutations = 1 + int(next() % 4);
		for (int m = 0; m < mutations && !file.empty(); ++m)
		{
			const size_t at = next() % file.size();
			switch (next() % 6)
			{
				case 0: file[at] = char(file[at] ^ char(1 << (next() % 8))); break;
				case 1: file[at] = char(next()); break;
				case 2:	// a little-endian 16- or 32-bit field set to an edge value
				{
					const unsigned v = interesting[next() % (sizeof(interesting) / sizeof(interesting[0]))];
					const size_t width = (next() & 1) ? 4 : 2;
					for (size_t b = 0; b < width && at + b < file.size(); ++b)
						file[at + b] = char((v >> (8 * b)) & 0xFF);
					break;
				}
				case 3: file.resize(at); break;
				case 4: file.insert(at, std::string(1 + next() % 16, char(next()))); break;
				default: file.erase(at, 1 + next() % 16); break;
			}
		}
		s_decodedFiles.push_back(file);
		const std::string &kept = s_decodedFiles.back();
		OpenALAudioDecoder *d = OpenALAudioDecoder::create(NEW OpenALMemorySource(kept.data(), Int(kept.size())));
		if (d)
		{
			++accepted;
			d->getTotalFrames();
			d->getMilesLengthMS();
			d->getLengthMS();
			samples.clear();
			d->readAll(samples, 1 << 20);
			decodedFrames += int(samples.size());
			if (d->rewind())
				d->read(piece.data(), Int(piece.size() / 2));
			d->read(piece.data(), -int(next() % 100));
			delete d;
		}
		s_decodedFiles.pop_back();
	}
	std::printf("mutations: %d files, %d accepted by a decoder, %d samples decoded\n", iterations, accepted, decodedFrames);
	check(true, "mutated files: no crash (the sanitizer builds check the rest)");
}

void testDecoders(const std::string &mp3)
{
	// 16-bit PCM, mono.
	const std::vector<short> tone = sine(5513, 1, 440.0, 22050);
	OpenALAudioDecoder *d = nullptr;
	std::vector<short> got = decodeAll(pcm16Wave(tone, 1, 22050), &d);
	check(d && d->getFormat() == OpenALAudioDecoder::FORMAT_PCM && d->getChannels() == 1 && d->getRate() == 22050
		&& d->getTotalFrames() == 5513 && got == tone, "16-bit PCM mono decodes to its samples");
	check(d && std::fabs(d->getLengthMS() - 5513 * 1000.0f / 22050) < 0.01f, "its decoded length in ms");
	// Miles' length (AIL_stream_ms_position): data bytes over the average bytes
	// per second, in whole milliseconds, 11026000 / 44100 = 250.02.
	check(d && d->getMilesLengthMS() == 250, "Miles' length: 250 ms, whole milliseconds");
	if (d)
	{
		// Rewind and read in odd-sized pieces: the same samples.
		d->rewind();
		std::vector<short> again(tone.size() + 333);
		Int at = 0, n;
		while ((n = d->read(&again[size_t(at)], 333)) > 0)
			at += n;
		again.resize(size_t(at));
		check(at == 5513 && again == tone, "rewound and read in pieces: the same");
	}
	delete d;

	// 8-bit PCM, stereo.
	std::string data8;
	for (int i = 0; i < 100; ++i)
	{
		data8 += char(i * 2);
		data8 += char(255 - i);
	}
	got = decodeAll(makeWave(1, 2, 11025, 8, 2, "", data8), &d);
	bool ok8 = d && d->getChannels() == 2 && got.size() == 200;
	for (int i = 0; ok8 && i < 100; ++i)
		ok8 = got[2 * i] == short((i * 2 - 128) << 8) && got[2 * i + 1] == short((255 - i - 128) << 8);
	check(ok8, "8-bit PCM stereo decodes (unsigned to signed 16)");
	delete d;

	// IMA ADPCM, mono and stereo, whole and partial last blocks, with and without a fact chunk.
	const std::vector<short> monoSrc = sine(2000, 1, 300.0, 22050, 20000.0);
	std::vector<short> expected;
	got = decodeAll(adpcmWave(monoSrc, 1, 22050, 256, expected, false), &d);
	check(d && d->getFormat() == OpenALAudioDecoder::FORMAT_IMA_ADPCM && got.size() >= 2000 && expected.size() == 2000
		&& std::equal(expected.begin(), expected.end(), got.begin()), "IMA ADPCM mono: the reference reconstruction, sample for sample");
	delete d;
	const std::vector<short> stereoSrc = sine(1500, 2, 500.0, 44100, 15000.0);
	const std::string stereoAdpcm = adpcmWave(stereoSrc, 2, 44100, 512, expected, true);
	got = decodeAll(stereoAdpcm, &d);
	check(d && d->getChannels() == 2 && d->getTotalFrames() == 1500 && got == expected,
		"IMA ADPCM stereo (partial last block, fact chunk): the reference reconstruction");
	{
		delete d;
		// Miles' ADPCM length is not the decoded one: 36304 frames at 22050 Hz
		// (1646.4 ms) in 512-byte blocks are 18278 data bytes at 11100 bytes/s:
		// 1646.67, so Miles said 1647 (as for the retail files).
		std::vector<short> reconstructed;
		decodeAll(adpcmWave(sine(36304, 1, 300.0, 22050, 20000.0), 1, 22050, 512, reconstructed, true), &d);
		std::printf("ADPCM: decoded %.2f ms, Miles' rule %d ms\n", d ? d->getLengthMS() : -1.0f, d ? d->getMilesLengthMS() : -1);
		check(d && d->getTotalFrames() == 36304 && d->getMilesLengthMS() == 1647,
			"IMA ADPCM: Miles' length from the data bytes over nAvgBytesPerSec (1647), not the frames (1646.4)");
	}
	delete d;
	double err = 0;
	for (size_t i = 0; i < expected.size() && i < stereoSrc.size(); ++i)
		err += std::fabs(double(expected[i]) - stereoSrc[i]);
	std::printf("ADPCM: mean error against the source %.1f\n", err / stereoSrc.size());
	check(err / stereoSrc.size() < 400.0, "and close to the source signal");

	// Rounding: to the nearest, ties to even (one retail MP3's length is an exact tie, Miles answered even).
	check(OpenALRoundedQuotient(5, 2) == 2 && OpenALRoundedQuotient(7, 2) == 4 && OpenALRoundedQuotient(3, 2) == 2
		&& OpenALRoundedQuotient(391984, 2) == 195992 && OpenALRoundedQuotient(391985, 2) == 195992
		&& OpenALRoundedQuotient(11026000, 44100) == 250 && OpenALRoundedQuotient(1, 0) == -1, "rounding: nearest, ties to even");

	// Malformed and unsupported files are refused with a reason.
	const char *why = nullptr;
	decodeAll("not audio at all", &d, &why);
	check(d == nullptr && why != nullptr, "garbage is refused");
	std::string floatData(16, '\0');
	decodeAll(makeWave(3, 1, 22050, 32, 4, "", floatData), &d, &why);
	check(d == nullptr && why && std::strstr(why, "unsupported"), "float WAVE is refused (unsupported encoding)");

	// MP3 (libmpg123).
	got = decodeAll(mp3, &d);
	const bool isMp3 = d && d->getFormat() == OpenALAudioDecoder::FORMAT_MP3 && d->getChannels() == 1 && d->getRate() == 22050;
	check(isMp3, "MP3: libmpg123 decoder, 22050 Hz mono");
	if (isMp3)
	{
		std::printf("MP3: %d frames decoded, length %.1f ms\n", int(got.size()), d->getLengthMS());
		check(std::fabs(d->getLengthMS() - 500.0f) < 30.0f && std::abs(int(got.size()) - d->getTotalFrames()) < 1152,
			"its length (frame scan) and the decoded frames: 0.5 s");
		// Miles' MP3 length is the file's bytes over the first frame's bit rate
		// (measured on the retail CBR tracks): 2481 bytes at 32 kbit/s. This
		// fixture is VBR (ffmpeg's LAME), for which Miles' answer is not known.
		check(d->getMilesLengthMS() == 620, "Miles' MP3 length rule: 2481 * 8 / 32 = 620 ms");
		double rms = 0;
		int crossings = 0;
		for (size_t i = 2205; i + 1 < got.size() && i < 8820; ++i)
		{
			rms += double(got[i]) * got[i];
			if ((got[i] < 0) != (got[i + 1] < 0))
				++crossings;
		}
		rms = std::sqrt(rms / (8820 - 2205));
		// 440 Hz: 880 sign changes a second, 264 in these 0.3 s.
		std::printf("MP3: rms %.0f, %d zero crossings in 0.3 s\n", rms, crossings);
		check(rms > 2000 && crossings > 240 && crossings < 290, "it is the 440 Hz tone");
		d->rewind();
		std::vector<short> first(1000);
		const Int n = d->read(first.data(), 1000);
		check(n == 1000 && std::equal(first.begin(), first.end(), got.begin()), "rewound: the same samples again");
	}
	delete d;
}

//-------------------------------------------------------------------------------------------------
// The manager on a loopback device.

const int kRate = 22050;
const int kFrameSamples = kRate / 30;	// one game frame of output
const double kSilence = 4.0;	// OpenAL Soft dithers its 16-bit output: silence is a level of about 1

struct Levels
{
	double left = 0, right = 0;
	double total() const { return left + right; }
};

// One game frame: mix a frame's worth of output, then the manager's update.
Levels frame(OpenALAudioManager &audio, int frames = 1)
{
	Levels l;
	std::vector<Short> out(size_t(kFrameSamples) * 2);
	long n = 0;
	for (int f = 0; f < frames; ++f)
	{
		audio.renderLoopback(out.data(), kFrameSamples);
		for (int i = 0; i < kFrameSamples; ++i)
		{
			l.left += double(out[2 * i]) * out[2 * i];
			l.right += double(out[2 * i + 1]) * out[2 * i + 1];
		}
		n += kFrameSamples;
		audio.update();
	}
	l.left = std::sqrt(l.left / n);
	l.right = std::sqrt(l.right / n);
	return l;
}

AudioHandle play(const char *name)
{
	AudioEventRTS event(name);
	return TheAudio->addAudioEvent(&event);
}

AudioHandle playAt(const char *name, Real x, Real y, Real z = 0.0f)
{
	Coord3D pos = { x, y, z };
	AudioEventRTS event(name, &pos);
	return TheAudio->addAudioEvent(&event);
}

void setListener(Real x, Real y, Real dirX, Real dirY)
{
	Coord3D pos = { x, y, 0.0f }, dir = { dirX, dirY, 0.0f };
	TheAudio->setListenerPosition(&pos, &dir);
}

bool near(double a, double b, double tolerance)
{
	return std::fabs(a - b) <= tolerance;
}

void testManager(OpenALAudioManager &audio)
{
	check(audio.getDevice() != nullptr && audio.isLoopback(), "the loopback device is open");
	check(audio.getNum2DSamples() == 4 && audio.getNum3DSamples() == 4 && audio.getNumStreams() == 3,
		"SampleCount2D / 3D sources made, StreamCount reported");
	audio.setVolume(1.0f, AudioAffect_All);
	audio.setVolume(0.8f, AudioAffect(AudioAffect_All | AudioAffect_SystemSetting));
	setListener(0, 0, 0, 1);
	frame(audio);
	const OpenALAudioManager::Statistics s0 = audio.getStatistics();

	// A 2D sound: requested, playing on a pool source at its volume, centred, then done.
	AudioHandle click = play("NativeClick");
	check(click >= AHSV_FirstHandle && audio.isCurrentlyPlaying(click), "a UI sound is accepted (requested counts as playing)");
	audio.update();
	check(audio.getSourceState(click) == AL_PLAYING && audio.getNumAvailable2DSamples() == 3, "it plays on a 2D source");
	check(near(audio.getSourceGain(click), 0.5 * 0.8, 1e-5), "its gain: event volume 50% times the sound volume 80%");
	Levels l = frame(audio, 3);
	std::printf("2D: level L %.0f R %.0f\n", l.left, l.right);
	check(l.total() > 1000 && near(l.left, l.right, l.total() * 0.02), "it is heard, centred");
	frame(audio, 6);	// 0.25 s in all
	check(!audio.isCurrentlyPlaying(click) && audio.getPlayingCount2D() == 0 && audio.getNumAvailable2DSamples() == 4,
		"it ends: no longer playing, its source back in the pool");
	l = frame(audio, 2);
	check(l.total() < kSilence, "and silence after");
	const OpenALAudioManager::Statistics s1 = audio.getStatistics();
	check(s1.filesDecoded == s0.filesDecoded + 1 && s1.samplesStarted == s0.samplesStarted + 1 && s1.completions == s0.completions + 1,
		"decoded once, started once, completed once");
	play("NativeClick");
	frame(audio, 9);
	check(audio.getStatistics().filesDecoded == s1.filesDecoded, "played again from the cache");

	// The other WAVE encodings play too.
	AudioHandle adpcm = play("NativeAdpcm");
	AudioHandle stereo = play("NativeStereo");
	audio.update();
	check(audio.getSourceState(adpcm) == AL_PLAYING && audio.getSourceState(stereo) == AL_PLAYING, "IMA ADPCM and stereo sounds play");
	l = frame(audio, 3);
	check(l.total() > 1000, "and are heard");
	frame(audio, 20);

	// 3D: placed relative to the listener (facing +y, +x is on the right).
	AudioHandle right = playAt("NativeWorld", 100, 0);
	audio.update();
	check(audio.getSourceState(right) == AL_PLAYING && audio.getNumAvailable3DSamples() == 3, "a positional sound plays on a 3D source");
	l = frame(audio, 3);
	std::printf("3D at +x: L %.0f R %.0f\n", l.left, l.right);
	check(l.right > 4 * l.left && l.right > 100, "at +x it is on the right");
	frame(audio, 30);
	setListener(0, 0, 0, -1);
	playAt("NativeWorld", 100, 0);
	audio.update();
	l = frame(audio, 3);
	std::printf("3D at +x, facing -y: L %.0f R %.0f\n", l.left, l.right);
	check(l.left > 4 * l.right && l.left > 100, "turned around, it is on the left");
	frame(audio, 30);
	// Distance: full volume up to MinRange (50), then inverse distance.
	setListener(0, 0, 0, 1);
	playAt("NativeWorld", 0, 50);
	audio.update();
	const Levels nearL = frame(audio, 3);
	frame(audio, 30);
	playAt("NativeWorld", 0, 400);
	audio.update();
	const Levels farL = frame(audio, 3);
	frame(audio, 30);
	std::printf("3D distance 50: %.0f, 400: %.0f (ratio %.3f)\n", nearL.total(), farL.total(), farL.total() / nearL.total());
	// (OpenAL's inverse distance clamped model as the device sets it up; Miles'
	// own output was not measured, so this checks the device, not Miles.)
	check(near(farL.total() / nearL.total(), 50.0 / 400.0, 0.03),
		"at 8 times MinRange, an eighth of the level (OpenAL's inverse distance model, MinRange as reference)");
	// A stereo file asked for as a 3D sound is refused, as Miles refused it.
	const UnsignedInt refused = audio.getStatistics().stereoPositionalRefused;
	playAt("NativeStereoWorld", 10, 10);
	audio.update();
	check(audio.getStatistics().stereoPositionalRefused == refused + 1 && audio.getPlayingCount3D() == 0, "a stereo positional sound is refused");

	// Volume categories, live.
	AudioHandle ui = play("NativeLong");
	AudioHandle world = playAt("NativeWorldLong", 20, 0);
	AudioHandle music = play("NativeTrack");
	audio.update();
	check(audio.getSourceState(ui) == AL_PLAYING && audio.getSourceState(world) == AL_PLAYING && audio.getSourceState(music) == AL_PLAYING,
		"a 2D sound, a 3D sound and music play together");
	check(audio.isMusicPlaying() && audio.getPlayingStreamCount() == 1, "the music is a stream");
	audio.setVolume(0.25f, AudioAffect(AudioAffect_Sound | AudioAffect_SystemSetting));
	audio.update();
	check(near(audio.getSourceGain(ui), 0.25, 1e-5) && near(audio.getSourceGain(world), 0.8, 1e-5) && near(audio.getSourceGain(music), 0.8, 1e-5),
		"the sound volume changes the 2D sound only");
	audio.setVolume(0.5f, AudioAffect(AudioAffect_Music | AudioAffect_SystemSetting));
	audio.setVolume(0.4f, AudioAffect(AudioAffect_Sound3D | AudioAffect_SystemSetting));
	audio.update();
	check(near(audio.getSourceGain(music), 0.5, 1e-5) && near(audio.getSourceGain(world), 0.4, 1e-5), "music and 3D volumes");
	// The fade towards MaxRange follows the listener while the sound plays (upstream's #3511).
	setListener(1520, 0, 0, 1);
	audio.update();
	const double faded = 0.4 * (1.0 - std::pow((1500.0 - 50.0) / (2000.0 - 50.0), 4.0));
	std::printf("3D gain at 1500 of 2000: %.4f (expected %.4f)\n", double(audio.getSourceGain(world)), faded);
	check(near(audio.getSourceGain(world), faded, 1e-4), "a playing 3D sound fades as the listener moves away");
	setListener(0, 0, 0, 1);
	audio.update();
	check(near(audio.getSourceGain(world), 0.4, 1e-5), "and is as loud as before when it returns");
	audio.setVolume(0.8f, AudioAffect(AudioAffect_All | AudioAffect_SystemSetting));
	audio.update();

	// Pause and resume (all categories); a pause drops pending play requests.
	frame(audio, 2);
	play("NativeClick");
	audio.pauseAudio(AudioAffect_All);
	check(audio.getSourceState(ui) == AL_PAUSED && audio.getSourceState(world) == AL_PAUSED && audio.getSourceState(music) == AL_PAUSED,
		"paused: the sources are AL_PAUSED");
	frame(audio);	// OpenAL Soft fades a paused source out over a few samples
	l = frame(audio, 10);
	check(l.total() < kSilence && audio.isCurrentlyPlaying(ui) && audio.isMusicPlaying() && audio.getPlayingCount2D() == 1,
		"silence, still playing, and the click requested before the pause is dropped");
	audio.resumeAudio(AudioAffect_All);
	check(audio.getSourceState(ui) == AL_PLAYING && audio.getSourceState(music) == AL_PLAYING, "resumed: AL_PLAYING");
	l = frame(audio, 2);
	check(l.total() > 1000, "and heard again");
	// Muting (a lost window focus) silences without stopping.
	audio.muteAudio(AudioManager::MuteAudioReason_WindowFocus);
	audio.update();
	check(audio.getSourceGain(ui) == 0.0f && audio.getSourceGain(music) == 0.0f && audio.getSourceState(music) == AL_PLAYING,
		"muted: gains zero, still playing");
	audio.unmuteAudio(AudioManager::MuteAudioReason_WindowFocus);
	audio.update();
	check(near(audio.getSourceGain(music), 0.8, 1e-5), "unmuted");

	// Stop it all for what follows.
	audio.killAudioEventImmediately(ui);
	audio.removeAudioEvent(AHSV_StopTheMusic);
	frame(audio);
	check(audio.getSourceState(ui) == 0 && !audio.isMusicPlaying() && audio.getPlayingStreamCount() == 0,
		"killAudioEventImmediately and AHSV_StopTheMusic stop at once");
	frame(audio, 70);
	check(audio.getPlayingCount2D() == 0 && audio.getPlayingCount3D() == 0, "all quiet");

	// Music streams and loops: the 0.5 s MP3 has played through 3 times after 2 s
	// (a pass counts once the buffer holding its end has been played).
	const UnsignedInt underruns = audio.getStatistics().streamUnderruns;
	AudioHandle track = play("NativeTrack");
	audio.update();
	check(audio.getSourceState(track) == AL_PLAYING, "the music track streams");
	l = frame(audio, 55);	// 1.83 s
	std::printf("music: level %.0f, 3 passes %d, 4 passes %d\n", l.total(), int(audio.hasMusicTrackCompleted("NativeTrack", 3)),
		int(audio.hasMusicTrackCompleted("NativeTrack", 4)));
	check(l.total() > 1000 && audio.hasMusicTrackCompleted("NativeTrack", 3) && !audio.hasMusicTrackCompleted("NativeTrack", 4),
		"after 1.83 s it is heard and has completed 3 passes, not 4");
	check(audio.isMusicPlaying() && audio.getStatistics().streamUnderruns == underruns, "it keeps looping, without underruns");
	// The next track (the track list: NativeTrack, NativeTrack2, a WAVE).
	const AsciiString next = audio.nextMusicTrack();
	frame(audio, 2);
	check(next == "NativeTrack2" && audio.hasMusicTrackCompleted("NativeTrack2", 0) && audio.getPlayingStreamCount() == 1,
		"nextMusicTrack stops the track and streams the next");
	// Fading out: TimeToFadeAudio (300 ms, 9 frames) to silence, then released.
	audio.removeAudioEvent(AHSV_StopTheMusicFade);
	audio.update();
	check(audio.getFadingCount() == 1 && audio.getPlayingStreamCount() == 0 && !audio.isMusicPlaying(), "fading: on the fade list");
	std::vector<double> levels;
	for (int i = 0; i < 12; ++i)
		levels.push_back(frame(audio).total());
	bool falling = true;
	for (int i = 1; i < 8; ++i)
		falling = falling && levels[i] < levels[i - 1];
	std::printf("fade levels:");
	for (double v : levels)
		std::printf(" %.0f", v);
	std::printf("\n");
	check(falling && levels[11] < kSilence && audio.getFadingCount() == 0, "the level falls frame by frame to silence, then it is released");

	// Speech: an uninterruptible dialog streams, disallows other speech until it ends.
	{
		AudioEventRTS speech("NativeSpeech");
		speech.setUninterruptible(TRUE);
		AudioHandle line = audio.addAudioEvent(&speech);
		audio.update();
		check(audio.getSourceState(line) == AL_PLAYING && audio.getDisallowSpeech(), "uninterruptible speech plays and disallows speech");
		AudioEventRTS other("NativeSpeech");
		check(audio.addAudioEvent(&other) == AHSV_NoSound, "other speech is refused meanwhile");
		l = frame(audio, 15);
		check(l.total() > 500 && !audio.isCurrentlyPlaying(line) && !audio.getDisallowSpeech() && audio.getPlayingStreamCount() == 0,
			"it is heard, ends, and speech is allowed again");
		// Stopped before its end, it must not keep other speech out (upstream's #3600).
		AudioEventRTS cut("NativeSpeech");
		cut.setUninterruptible(TRUE);
		line = audio.addAudioEvent(&cut);
		audio.update();
		const Bool locked = audio.getDisallowSpeech();
		audio.killAudioEventImmediately(line);
		audio.update();
		check(locked && !audio.isCurrentlyPlaying(line) && !audio.getDisallowSpeech(), "speech stopped halfway allows other speech again");
	}

	// Loops and portions (MilesAudioManager::notifyOfAudioCompletion's rules).
	OpenALAudioManager::Statistics before = audio.getStatistics();
	AudioHandle loop = play("NativeLoop");
	frame(audio, 15);
	OpenALAudioManager::Statistics after = audio.getStatistics();
	check(!audio.isCurrentlyPlaying(loop) && after.samplesStarted - before.samplesStarted == 3 && after.completions - before.completions == 3,
		"LoopCount = 3: played three times");
	before = after;
	AudioHandle portions = play("NativeAttackDecay");
	frame(audio, 15);
	after = audio.getStatistics();
	check(!audio.isCurrentlyPlaying(portions) && after.samplesStarted - before.samplesStarted == 3, "attack, sound and decay: three portions");
	before = after;
	AudioHandle forever = play("NativeLoopForever");
	frame(audio, 15);
	check(audio.isCurrentlyPlaying(forever) && audio.getSourceState(forever) == AL_PLAYING
		&& audio.getStatistics().samplesStarted - before.samplesStarted == 1, "LoopCount = 0 loops on (the source loops: no gaps)");
	audio.removeAudioEvent(forever);
	frame(audio, 6);
	check(!audio.isCurrentlyPlaying(forever), "removeAudioEvent lets the current loop finish, then it stops");

	// Limits and priorities.
	AudioHandle limited[3] = { play("NativeLimited"), play("NativeLimited"), play("NativeLimited") };
	check(limited[0] >= AHSV_FirstHandle && limited[1] >= AHSV_FirstHandle && limited[2] == AHSV_NoSound, "Limit = 2: a third is refused");
	frame(audio, 6);
	AudioHandle low[4];
	for (AudioHandle &h : low)
		h = play("NativeLowForever");
	audio.update();
	check(audio.getNumAvailable2DSamples() == 0, "four looping LOWEST sounds take every 2D source");
	check(play("NativeLowest") == AHSV_NoSound, "another LOWEST sound is refused (nothing lower to kill)");
	AudioHandle high = play("NativeHigh");
	audio.update();
	int lowPlaying = 0;
	for (AudioHandle h : low)
		lowPlaying += audio.getSourceState(h) == AL_PLAYING ? 1 : 0;
	check(audio.getSourceState(high) == AL_PLAYING && lowPlaying == 3, "a HIGH sound takes the source of a LOWEST one");
	audio.stopAudio(AudioAffect_Sound);
	frame(audio);
	check(audio.getPlayingCount2D() == 0 && audio.getNumAvailable2DSamples() == 4, "stopAudio(AudioAffect_Sound) stops them all");

	// The cache: within AudioFootprintInBytes; unused files are evicted for new ones.
	const UnsignedInt footprint = audio.getAudioSettings()->m_maxCacheSize;
	before = audio.getStatistics();
	AudioHandle big = play("NativeBig");
	audio.update();
	after = audio.getStatistics();
	std::printf("cache: %u of %u bytes, %u eviction(s)\n", audio.getCacheBytes(), footprint, after.cacheEvictions - before.cacheEvictions);
	check(audio.getSourceState(big) == AL_PLAYING && after.cacheEvictions > before.cacheEvictions && audio.getCacheBytes() <= footprint,
		"a large file evicts unused ones and plays");
	check(play("NativeHuge") >= AHSV_FirstHandle, "a file larger than the footprint is requested");
	audio.update();
	check(audio.getStatistics().cacheRefusals == after.cacheRefusals + 1 && audio.getPlayingCount2D() == 1, "but does not fit, and is not played");
	check(audio.getStatistics().bytesDecoded == after.bytesDecoded, "and is not decoded first (its size is known from its header)");
	audio.killAudioEventImmediately(big);
	frame(audio);

	// A missing file plays nothing.
	before = audio.getStatistics();
	play("NativeMissing");
	audio.update();
	check(audio.getStatistics().decodeFailures == before.decodeFailures + 1 && audio.getPlayingCount2D() == 0, "a missing sound file plays nothing");

	// Lengths.
	check(audio.getFileLengthMS("Data\\Audio\\Sounds\\nclick.wav") == 250.0f
		&& audio.getFileLengthMS("Data\\Audio\\Tracks\\tone.mp3") == 620.0f
		&& audio.getFileLengthMS("Data\\Audio\\Sounds\\nmissing.wav") == 0.0f,
		"getFileLengthMS: Miles' whole milliseconds for WAVE and MP3, 0 for a missing file");
	AudioEventRTS attackDecay("NativeAttackDecay");
	check(audio.getAudioLengthMS(&attackDecay) == 300.0f, "getAudioLengthMS: attack, sound and decay");

	// A forced sound (mission briefings) plays at once on a source of its own.
	AudioEventRTS forced("NativeClick");
	audio.friend_forcePlayAudioEventRTS(&forced);
	l = frame(audio, 2);
	check(l.total() > 500 && audio.getNumAvailable2DSamples() == 4, "friend_forcePlayAudioEventRTS plays outside the pools");
	frame(audio, 10);

	// reset() stops everything and drops the requests.
	AudioHandle playing = play("NativeLong");
	audio.update();
	AudioHandle pending = play("NativeClick");
	audio.reset();
	check(!audio.isCurrentlyPlaying(playing) && !audio.isCurrentlyPlaying(pending) && audio.getPlayingCount2D() == 0, "reset stops all");
	check(audio.getStatistics().alErrors == 0, "no OpenAL errors");
}

// A map's own sounds (level-specific AudioEventInfos) are deleted by reset();
// a cached file they loaded must not keep pointing to them. The file is used
// again by an INI sound, then a higher priority file needs its space while it
// plays (the cache frees in-use files of lower priority: the priority read).
void testCacheAcrossReset(OpenALAudioManager &audio)
{
	frame(audio, 2);
	AudioEventInfo *base = audio.findAudioEventInfo("NativeLevelBase");
	check(base != nullptr, "the INI sound a map's sound is based on");
	if (base == nullptr)
		return;
	DynamicAudioEventInfo *levelInfo = newInstance(DynamicAudioEventInfo)(*base);
	levelInfo->overrideAudioName("NativeLevelSound");
	audio.addAudioEventInfo(levelInfo);
	check(levelInfo->isLevelSpecific(), "a level-specific sound");
	const OpenALAudioManager::Statistics s0 = audio.getStatistics();
	AudioHandle level = play("NativeLevelSound");
	frame(audio, 3);
	check(audio.getSourceState(level) == AL_PLAYING && audio.getStatistics().filesDecoded == s0.filesDecoded + 1,
		"the map's sound plays, its file decoded into the cache");
	audio.killAudioEventImmediately(level);
	frame(audio);
	audio.reset();
	check(audio.findAudioEventInfo("NativeLevelSound") == nullptr, "reset deletes the map's sound");

	// The same file for an INI sound: a cache hit.
	AudioHandle reuse = play("NativeLevelBase");
	frame(audio, 2);
	const OpenALAudioManager::Statistics s1 = audio.getStatistics();
	check(audio.getSourceState(reuse) == AL_PLAYING && s1.filesDecoded == s0.filesDecoded + 1, "an INI sound plays the cached file");
	// A HIGH sound needs more than the unused files: the LOW file in use goes.
	AudioHandle big = play("NativeBigHigh");
	frame(audio);
	const OpenALAudioManager::Statistics s2 = audio.getStatistics();
	check(audio.getSourceState(big) == AL_PLAYING && !audio.isCurrentlyPlaying(reuse) && s2.cacheEvictions > s1.cacheEvictions
		&& audio.getCacheBytes() <= audio.getAudioSettings()->m_maxCacheSize,
		"a higher priority file evicts a lower priority one in use, which stops");
	audio.killAudioEventImmediately(big);
	frame(audio, 2);
	check(audio.getPlayingCount2D() == 0, "all quiet again");
}

// Mixes FRAMES game frames of output without updating the manager (a frame
// whose update is late): returns the level.
Levels renderOnly(OpenALAudioManager &audio, int frames)
{
	Levels l;
	std::vector<Short> out(size_t(kFrameSamples) * 2);
	for (int f = 0; f < frames; ++f)
	{
		audio.renderLoopback(out.data(), kFrameSamples);
		for (int i = 0; i < kFrameSamples; ++i)
		{
			l.left += double(out[2 * i]) * out[2 * i];
			l.right += double(out[2 * i + 1]) * out[2 * i + 1];
		}
	}
	const double n = double(kFrameSamples) * (frames > 0 ? frames : 1);
	l.left = std::sqrt(l.left / n);
	l.right = std::sqrt(l.right / n);
	return l;
}

// The OpenAL buffers that exist (OpenAL Soft names them from 1 up).
int liveBuffers()
{
	int n = 0;
	for (ALuint id = 1; id < 8192; ++id)
		n += alIsBuffer(id) ? 1 : 0;
	return n;
}

// A sound whose source ended but was not polled yet (no update since) is not
// restarted by a pause and resume (Miles' AIL_resume_sample does not restart
// an ended sample): it completes at the next update.
void testPauseEndedSound(OpenALAudioManager &audio)
{
	frame(audio, 2);
	AudioHandle shortSound = play("NativeLowest");	// nshort, 0.1 s
	audio.update();
	check(audio.getSourceState(shortSound) == AL_PLAYING, "a 0.1 s sound plays");
	renderOnly(audio, 6);	// 0.2 s of output, no update
	check(audio.getSourceState(shortSound) == AL_STOPPED && audio.isCurrentlyPlaying(shortSound), "its source ended, not yet polled");
	audio.pauseAudio(AudioAffect_All);
	audio.resumeAudio(AudioAffect_All);
	check(audio.getSourceState(shortSound) != AL_PLAYING, "pause and resume do not restart it");
	const Levels l = renderOnly(audio, 2);
	audio.update();
	check(l.total() < kSilence && !audio.isCurrentlyPlaying(shortSound), "silent, and it completes at the next update");
	frame(audio, 2);
}

// A sample's next portion or loop opens its file while the previous one may
// still be attached to the source: evicting that one must not leak its buffer.
void testEvictionOfAttachedBuffer(OpenALAudioManager &audio)
{
	frame(audio, 2);
	AudioSettings *settings = audio.friend_getAudioSettings();
	const UnsignedInt savedFootprint = settings->m_maxCacheSize;
	// Room for one 0.1 s file: each portion evicts the one before.
	settings->m_maxCacheSize = 2205 * 2;
	const UnsignedInt errors = audio.getStatistics().alErrors;
	const UnsignedInt evictions = audio.getStatistics().cacheEvictions;
	AudioHandle portions = play("NativeEvictPortions");
	frame(audio, 15);
	const OpenALAudioManager::Statistics s = audio.getStatistics();
	std::printf("eviction: %u evicted, %d buffers for %u cached files, %u AL errors\n", s.cacheEvictions - evictions, liveBuffers(),
		audio.getCacheEntryCount(), s.alErrors - errors);
	check(!audio.isCurrentlyPlaying(portions) && s.cacheEvictions - evictions >= 3 && audio.getCacheEntryCount() == 1,
		"three portions in a one-file cache: each evicts the previous");
	check(liveBuffers() == int(audio.getCacheEntryCount()), "no OpenAL buffer outlives its cache entry");
	check(s.alErrors == errors, "and no OpenAL error");
	settings->m_maxCacheSize = savedFootprint;
}

// Music passes are counted as they are heard, each one: a 1000-frame track
// loops eight times within one stream buffer.
void testMusicPasses(OpenALAudioManager &audio)
{
	audio.removeAudioEvent(AHSV_StopTheMusic);
	frame(audio, 2);
	AudioHandle track = play("NativeShortTrack");
	audio.update();
	check(audio.getSourceState(track) == AL_PLAYING, "a 1000-frame music track streams");
	bool exact = true;
	for (int f = 1; f <= 40; ++f)
	{
		frame(audio);
		const int passes = f * kFrameSamples / 1000;
		const bool got = audio.hasMusicTrackCompleted("NativeShortTrack", passes);
		const bool notMore = !audio.hasMusicTrackCompleted("NativeShortTrack", passes + 1);
		if (!got || !notMore)
		{
			if (exact)
				std::printf("music passes: after %d frames (%d samples) expected %d passes: %d, not %d: %d\n", f, f * kFrameSamples,
					passes, int(got), passes + 1, int(notMore));
			exact = false;
		}
	}
	check(exact, "after each frame: exactly the passes heard (samples played / 1000)");
	audio.removeAudioEvent(AHSV_StopTheMusic);
	frame(audio, 2);
}

// Streams play on while update() is late (a map load): a 4 s speech line,
// 3 s of output mixed without an update, only the refill thread feeding it.
// The loopback device mixes as fast as it is asked (a frame, 1/30 s of output,
// in far less time), so the test hands off to the refill thread after each
// frame: it waits until the stream's played buffers are back in the queue
// (AL_BUFFERS_PROCESSED 0: the thread has serviced the stream), however long
// the scheduler keeps the thread waiting (up to 10 s a frame: a machine under
// load), instead of assuming the thread runs within a fixed sleep. Without a
// refill thread nothing requeues them: the first wait times out (no later
// one is waited for) and the line runs dry after its 4 queued buffers (1.5 s).
void testStalledUpdate(OpenALAudioManager &audio)
{
	frame(audio, 2);
	const UnsignedInt underruns = audio.getStatistics().streamUnderruns;
	AudioHandle line = play("NativeLongSpeech");
	audio.update();
	check(audio.getSourceState(line) == AL_PLAYING, "a 4 s speech line streams");
	const ALuint source = audio.getSourceOfHandle(line);
	int silent = 0, firstSilent = -1, timeouts = 0;
	double longestWait = 0;
	for (int f = 0; f < 90; ++f)
	{
		const Levels l = renderOnly(audio, 1);
		if (l.total() < 1000)
		{
			if (firstSilent < 0)
				firstSilent = f;
			++silent;
		}
		const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
		const std::chrono::steady_clock::time_point deadline = start + std::chrono::seconds(timeouts ? 0 : 10);
		ALint processed = 1;
		for (;;)
		{
			alGetSourcei(source, AL_BUFFERS_PROCESSED, &processed);
			if (processed == 0 || std::chrono::steady_clock::now() >= deadline)
				break;
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		timeouts += processed != 0;
		longestWait = std::max(longestWait, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
	}
	std::printf("stalled update: %d silent frames of 90 (first %d); the refill thread's longest service %.3f s, %d timeouts\n",
		silent, firstSilent, longestWait, timeouts);
	check(timeouts == 0, "after every frame the refill thread requeued the played buffers (no update)");
	check(silent == 0, "3 s without an update: heard throughout");
	audio.update();
	check(audio.getSourceState(line) == AL_PLAYING && audio.getStatistics().streamUnderruns == underruns,
		"still playing, without an underrun");
	frame(audio, 40);
	check(!audio.isCurrentlyPlaying(line), "and it ends");
}

// Frames until HANDLE no longer plays (at most LIMIT).
int framesUntilEnd(OpenALAudioManager &audio, AudioHandle handle, int limit)
{
	int n = 0;
	while (audio.isCurrentlyPlaying(handle) && n < limit)
	{
		frame(audio);
		++n;
	}
	return n;
}

// PitchShift: MilesAudioManager set a 2D sample's rate before AIL_set_sample_file,
// which resets it to the file's rate (measured on the retail mss32.dll), so 2D
// sounds play unshifted; 3D samples get the rate after their file: shifted.
void testPitchShift(OpenALAudioManager &audio)
{
	frame(audio, 2);
	AudioHandle flat = play("NativePitched2D");
	audio.update();
	ALfloat pitch2D = 0.0f;
	alGetSourcef(audio.getSourceOfHandle(flat), AL_PITCH, &pitch2D);
	const int frames2D = framesUntilEnd(audio, flat, 60);
	AudioHandle shifted = playAt("NativePitched3D", 0, 10);
	audio.update();
	ALfloat pitch3D = 0.0f;
	alGetSourcef(audio.getSourceOfHandle(shifted), AL_PITCH, &pitch3D);
	const int frames3D = framesUntilEnd(audio, shifted, 60);
	std::printf("pitch shift 1.5: 2D pitch %.2f, ended after %d frames; 3D pitch %.2f, ended after %d frames\n", pitch2D, frames2D,
		pitch3D, frames3D);
	check(pitch2D == 1.0f && frames2D >= 29 && frames2D <= 31, "a 2D sound's PitchShift is lost, as Miles lost it: 1 s plays 1 s");
	check(near(pitch3D, 1.5, 1e-6) && frames3D >= 19 && frames3D <= 21, "a 3D sound's PitchShift applies: 1 s plays 0.67 s");
}

// A loop with a Delay (MilesAudioManager::startNextLoop): each pass is
// requested again after its delay, and the sound counts as playing meanwhile.
void testDelayedLoop(OpenALAudioManager &audio)
{
	frame(audio, 2);
	const UnsignedInt started = audio.getStatistics().samplesStarted;
	AudioHandle h = play("NativeDelayedLoop");	// 0.1 s, LoopCount 2, Delay 200 ms
	int starts[3] = { -1, -1, -1 };
	int n = 0, endedAt = -1;
	bool playingThroughout = true;
	for (int f = 1; f <= 60 && endedAt < 0; ++f)
	{
		frame(audio);
		const int now = int(audio.getStatistics().samplesStarted - started);
		while (n < now && n < 3)
			starts[n++] = f;
		if (!audio.isCurrentlyPlaying(h))
		{
			// Not playing before the second pass started: the gap was not covered.
			if (n < 2)
				playingThroughout = false;
			endedAt = f;
		}
	}
	std::printf("delayed loop: started at frames %d and %d (%d starts), ended at %d\n", starts[0], starts[1], n, endedAt);
	check(n == 2 && starts[0] >= 6 && starts[1] - starts[0] >= 3 + 6 && endedAt > starts[1] && playingThroughout,
		"Delay 200 ms: the first pass after 6 frames, the second 0.1 s + 200 ms later (re-requested), then it ends");
}

// The null backend: a real device, real time.
void testNullDevice(OpenALAudioManager &audio)
{
	audio.closeDevice();
	check(audio.getDevice() == nullptr, "the loopback device closes");
	audio.setLoopback(0);
	audio.openDevice();
	check(audio.getDevice() != nullptr && !audio.isLoopback(), "a playback device opens (ALSOFT_DRIVERS=null)");
	std::printf("OpenAL: device '%s', %u provider(s)\n", audio.getOpenedDeviceName().str(), audio.getProviderCount());
	if (audio.getDevice() == nullptr)
		return;
	check(audio.getProviderCount() >= 1 && audio.getProviderIndex(audio.getProviderName(0)) == 0, "devices are the providers");
	audio.selectProvider(0);
	check(audio.getDevice() != nullptr && audio.getSelectedProvider() == 0, "selecting a provider opens its device");
	AudioHandle click = play("NativeClick");
	audio.update();
	check(audio.getSourceState(click) == AL_PLAYING, "a sound plays on it");
	const auto start = std::chrono::steady_clock::now();
	double seconds = 0;
	while (audio.isCurrentlyPlaying(click) && seconds < 5.0)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
		audio.update();
		seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
	}
	std::printf("OpenAL: the 0.25 s sound ended after %.2f s\n", seconds);
	check(seconds >= 0.2 && seconds < 2.0, "and ends in real time");
	Coord3D pos = { 1.0f, 2.0f, 3.0f };
	audio.setListenerPosition(&pos, &pos);
	audio.update();
	ALfloat x = 0, y = 0, z = 0;
	alGetListener3f(AL_POSITION, &x, &y, &z);
	check(x == 1.0f && y == 2.0f && z == 3.0f, "the listener follows the engine's listener position");
}

/// Where SIGNAL (interleaved, CHANNELS) starts in the stereo OUT: the offset
/// in [0, MAXOFFSET] frames with the least difference over a window from the
/// signal's middle (its start may be silent; OpenAL Soft dithers: the
/// output never is).
size_t alignment(const std::vector<Short> &out, const int16_t *signal, size_t frames, int channels, size_t maxOffset)
{
	size_t best = 0;
	double bestDiff = -1;
	const size_t window = std::min<size_t>(frames / 2, 8000), from = frames / 2;
	for (size_t o = 0; o <= maxOffset && (o + from + window) * 2 <= out.size(); ++o)
	{
		double d = 0;
		for (size_t k = from; k < from + window; ++k)
			d += std::fabs(double(out[(o + k) * 2]) - signal[k * channels]);
		if (bestDiff < 0 || d < bestDiff)
			bestDiff = d, best = o;
	}
	return best;
}

// The movies' sound output (batch 42): a channel on the loopback device.
// RENDER mixes FRAMES of output (stereo) into OUT, appended.
void renderInto(OpenALAudioManager &audio, std::vector<Short> &out, int frames)
{
	const size_t at = out.size();
	out.resize(at + size_t(frames) * 2);
	audio.renderLoopback(&out[at], frames);
}

void testMovieChannel(OpenALAudioManager &audio)
{
	const unsigned before = audio.getMovieChannelCount();
	check(audio.getHandleForBink() == static_cast<void *>(static_cast<rtsmovie::AudioDevice *>(&audio)),
		"movies: the Bink handle is the manager's movie output (not null: batch 26's blocker)");
	std::shared_ptr<rtsmovie::AudioChannel> channel = audio.openMovieChannel(kRate, 2);
	check(channel && channel->rate() == kRate && channel->channels() == 2 && audio.getMovieChannelCount() == before + 1,
		"movies: a stereo channel at the device's rate opens");
	if (!channel)
		return;
	check(!audio.openMovieChannel(kRate, 3) && !audio.openMovieChannel(10, 2), "movies: 3 channels or 10 Hz are refused");
	// A second of noise (a fixed generator): the output must be it, sample for sample.
	const int n = kRate;
	std::vector<Short> pcm(size_t(n) * 2);
	unsigned seed = 12345;
	for (Short &s : pcm)
	{
		seed = seed * 1103515245u + 12345u;
		s = Short(int((seed >> 16) % 20001) - 10000);
	}
	pcm[0] = 12000;	// a first frame that is not silence (the start is found by it)
	check(channel->queue(0, pcm.data(), n) == n && channel->pending() == n, "movies: a second queued, pending");
	int64_t heard = -1;
	check(channel->played(heard) && heard == 0, "movies: nothing heard before the output mixes");
	std::vector<Short> out;
	const int step = kRate / 50;	// 20 ms
	int64_t worst = 0;
	int start = -1;
	for (int i = 0; i < 70; ++i)
	{
		renderInto(audio, out, step);
		channel->played(heard);
		if (start < 0)
			for (size_t f = 0; f < out.size() / 2; ++f)
				if (std::abs(out[f * 2]) > 1000)	// the first frame's 12000 (not the dither)
				{
					start = int(f);
					break;
				}
		if (start >= 0)
		{
			const int64_t mixed = std::min<int64_t>(int64_t(out.size() / 2) - start, n);
			worst = std::max<int64_t>(worst, std::llabs(heard - mixed));
		}
	}
	long off = 0;
	for (int f = 0; start >= 0 && f < n && size_t(start + f) * 2 + 1 < out.size(); ++f)
		off += std::abs(out[size_t(start + f) * 2] - pcm[size_t(f) * 2]) > 2 || std::abs(out[size_t(start + f) * 2 + 1] - pcm[size_t(f) * 2 + 1]) > 2;
	std::printf("movies: the channel started %d frames into the output; heard vs mixed differs by %lld at most; %ld of %d frames off\n", start,
		(long long)worst, off, n);
	if (off && start >= 0)
		std::printf("movies: first frames out %d %d, %d %d, %d %d; queued %d %d, %d %d, %d %d\n", out[size_t(start) * 2], out[size_t(start) * 2 + 1],
			out[size_t(start) * 2 + 2], out[size_t(start) * 2 + 3], out[size_t(start) * 2 + 4], out[size_t(start) * 2 + 5], pcm[0], pcm[1], pcm[2], pcm[3],
			pcm[4], pcm[5]);
	check(start >= 0 && start <= step && worst <= 64, "movies: its clock is the frames mixed (the output's own latency, at most 64 frames)");
	check(off == 0, "movies: the output is the queued sound, sample for sample (direct channels, unit gain; OpenAL's dither +-2)");
	check(channel->pending() == 0 && channel->played(heard) && heard == n, "movies: all heard, nothing pending");
	// An underrun: the output ran dry and starts again when sound comes.
	const UnsignedInt underruns = audio.getStatistics().movieUnderruns;
	channel->queue(0, pcm.data(), step);
	channel->played(heard);	// (the refill's service, as the refill thread's within 10 ms)
	renderInto(audio, out, step);
	channel->played(heard);
	audio.update();
	check(heard == n + step && audio.getStatistics().movieUnderruns == underruns + 1, fmtd("movies: after running dry it plays on (heard %lld, underruns %u)",
		(long long)heard, audio.getStatistics().movieUnderruns - underruns));
	// The refill thread alone feeds it (no played(), no update(): a loading
	// screen's loop): a second queued, mixed in 20 ms steps with pauses for
	// the thread; the output is the sound whole.
	{
		channel->flush(7);
		channel->queue(7, pcm.data(), n);
		std::vector<Short> alone;
		for (int i = 0; i < 60; ++i)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(15));
			renderInto(audio, alone, step);
		}
		const size_t at = alignment(alone, pcm.data(), size_t(n), 2, size_t(step) * 4);
		// (A source the refill thread starts between two mixes is faded in
		// over its first 64 frames by OpenAL Soft: compared from there.)
		long wrong = 0;
		for (int f = 64; f < n && (at + size_t(f)) * 2 + 1 < alone.size(); ++f)
			wrong += std::abs(alone[(at + size_t(f)) * 2] - pcm[size_t(f) * 2]) > 2;
		check(alone.size() / 2 >= at + size_t(n) && wrong == 0, fmtd("movies: the refill thread alone feeds the channel (%ld frames off after "
			"the first 64, start %zu)", wrong, at));
		channel->flush(0);
	}
	// The gain (Bink's volume): half.
	channel->setGain(0.5f);
	out.clear();
	channel->queue(0, pcm.data(), n / 2);
	for (int i = 0; i < 30; ++i)
	{
		channel->played(heard);
		renderInto(audio, out, step);
	}
	double a = 0, b = 0;
	for (size_t f = 4000; f < 8000 && f * 2 < out.size(); ++f)
		a += std::fabs(double(out[f * 2])), b += std::fabs(double(pcm[(f % size_t(n)) * 2]));
	(void)b;
	double inRms = 0, outRms = 0;
	for (size_t f = 2000; f < 9000 && f * 2 < out.size(); ++f)
		outRms += double(out[f * 2]) * out[f * 2];
	for (int f = 0; f < 7000; ++f)
		inRms += double(pcm[size_t(f) * 2]) * pcm[size_t(f) * 2];
	const double ratio = std::sqrt(outRms / std::max(1.0, inRms));
	check(ratio > 0.45 && ratio < 0.55, fmtd("movies: gain 0.5 halves it (%.3f)", ratio));
	channel->setGain(1.0f);
	// A flush: generation 1; generation 0's sound refused.
	channel->flush(1);
	check(channel->played(heard) && heard == 0 && channel->pending() == 0, "movies: a flush forgets what was queued and heard");
	check(channel->queue(0, pcm.data(), 100) == 0 && channel->queue(1, pcm.data(), 100) == 100, "movies: the old generation is refused, the new taken");
	// The FIFO holds four seconds.
	channel->flush(2);
	int taken = 0;
	for (int i = 0; i < 6; ++i)
		taken += channel->queue(2, pcm.data(), n);
	// (The refill thread may move up to the source's four buffers, 8192
	// frames, out of the FIFO meanwhile.)
	check(taken >= 4 * n && taken <= 4 * n + 8192, fmtd("movies: the FIFO takes four seconds (and what the source's buffers took meanwhile) "
		"and refuses the rest (%d of %d)", taken, 6 * n));
	// Let go of: deleted at the next update.
	channel.reset();
	audio.update();
	check(audio.getMovieChannelCount() == before, "movies: a channel let go of is deleted at the next update");
	// The device closing under an open channel: orphaned.
	std::shared_ptr<rtsmovie::AudioChannel> orphan = audio.openMovieChannel(kRate, 1);
	audio.closeDevice();
	check(orphan && !orphan->played(heard) && orphan->queue(0, pcm.data(), 10) == 0 && audio.getHandleForBink() == nullptr &&
			audio.getMovieChannelCount() == 0 && !audio.openMovieChannel(kRate, 2),
		"movies: closing the device orphans its channels (no clock, samples refused) and the handle is gone");
	orphan->setGain(0.3f);
	orphan->flush(3);
	orphan.reset();
	audio.setLoopback(kRate);
	audio.openDevice();
	check(audio.getHandleForBink() != nullptr, "movies: reopened, the handle is back");
}

#if defined(RTS_HAVE_FFMPEG_VIDEO)
/// A sound output that keeps what it is given (the reference decode).
struct Capture : rtsmovie::AudioChannel
{
	std::mutex lock;
	std::vector<int16_t> pcm;
	uint32_t gen = 0;
	int r, c;
	Capture(int rate_, int channels_) : r(rate_), c(channels_) {}
	virtual int queue(uint32_t g, const int16_t *data, int frames) override
	{
		std::lock_guard<std::mutex> l(lock);
		if (g != gen)
			return 0;
		pcm.insert(pcm.end(), data, data + size_t(frames) * c);
		return frames;
	}
	virtual void flush(uint32_t g) override
	{
		std::lock_guard<std::mutex> l(lock);
		gen = g;
		pcm.clear();
	}
	virtual bool played(int64_t &) override { return false; }
	virtual int64_t pending() override { return 0; }
	virtual void setGain(float) override {}
	virtual void setPaused(bool) override {}
	virtual int rate() const override { return r; }
	virtual int channels() const override { return c; }
};

struct StepClock : rtsmovie::Clock
{
	int64_t t = 0;
	virtual int64_t now() override { return t; }
};

void testMovieSync(OpenALAudioManager &audio, const std::string &file)
{
	std::ifstream f(file, std::ios::binary);
	std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
	std::string why;
	std::unique_ptr<rtsmovie::Playback> ref = rtsmovie::Playback::open(std::vector<uint8_t>(bytes), &why);
	check(ref && ref->info().hasAudio, "movie: the fixture opens, with sound (" + why + ")");
	if (!ref)
		return;
	const rtsmovie::Info info = ref->info();
	// The reference: the decoder's sound on its own (a step clock, every frame taken).
	std::shared_ptr<Capture> capture = std::make_shared<Capture>(info.audioRate, info.audioChannels);
	StepClock clock;
	ref->setClock(&clock);
	ref->attachAudio(capture);
	ref->start(&why);
	for (int k = 0; k < info.frameCount; ++k)
	{
		clock.t = (int64_t(k) * 1000000 * info.fpsDen + info.fpsNum - 1) / info.fpsNum;
		while (!ref->isFrameReady())
			ref->waitDecoded(k, 10);
		ref->frameDecompress();
		if (k + 1 < info.frameCount)
			ref->frameNext();
	}
	ref->waitDecoded(info.frameCount, 5000);
	const std::vector<int16_t> expected = capture->pcm;
	ref.reset();
	// The device at the movie's rate (no resampling), the player's channel.
	audio.closeDevice();
	audio.setLoopback(info.audioRate);
	audio.openDevice();
	std::shared_ptr<rtsmovie::AudioChannel> channel = audio.openMovieChannel(info.audioRate, info.audioChannels);
	std::unique_ptr<rtsmovie::Playback> p = rtsmovie::Playback::open(std::vector<uint8_t>(bytes), &why);
	check(channel && p, "movie: a channel and the movie open");
	if (!channel || !p)
		return;
	p->attachAudio(channel);
	p->start(&why);
	// The output mixed in steps of 10 ms; after each, the frame due by the
	// sound is shown (Display::update's rule). Each frame's time against
	// the sound heard when it became ready.
	const int step = info.audioRate / 100;
	std::vector<Short> out;
	int shown = 0, late = 0, early = 0, audioClock = 0;
	double worst = 0;
	const auto wallStart = std::chrono::steady_clock::now();
	for (int i = 0; i < 2000 && shown < info.frameCount; ++i)
	{
		// (The decoder is far ahead of 10 ms steps at full speed: wait for its sound.)
		for (int w = 0; w < 200 && channel->pending() < step && !p->stats().ended; ++w)
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		renderInto(audio, out, step);
		while (shown < info.frameCount)
		{
			p->waitDecoded(p->frameIndex(), 50);
			if (!p->isFrameReady())
				break;
			int64_t heard = 0;
			channel->played(heard);
			const double soundTime = double(heard) / info.audioRate;
			const double frameTime = double(p->frameIndex()) * info.fpsDen / info.fpsNum;
			const double d = soundTime - frameTime;
			worst = std::max(worst, std::fabs(d));
			early += d < -0.0005;
			late += d > double(step) / info.audioRate + 0.0005;
			audioClock += p->stats().audioClock ? 1 : 0;
			p->frameDecompress();
			++shown;
			if (p->frameIndex() + 1 < info.frameCount)
				p->frameNext();
			else
				break;
		}
	}
	// The rest of the sound.
	for (int i = 0; i < 100 && (channel->pending() > 0 || !p->stats().ended); ++i)
		renderInto(audio, out, step);
	const rtsmovie::Stats s = p->stats();
	std::printf("movie: %d of %d frames shown by the sound's clock (%d by the sound), %d early, %d late, worst %.4f s; %.2f s of wall time\n", shown,
		info.frameCount, audioClock, early, late, worst, std::chrono::duration<double>(std::chrono::steady_clock::now() - wallStart).count());
	check(shown == info.frameCount && audioClock == shown && early == 0 && late == 0 && s.skipped == 0,
		"movie: every frame is shown when the sound heard reaches its time, within one 10 ms mixing step, none skipped");
	// The output: the decoded sound, sample for sample, after the silence before it started.
	const size_t start = alignment(out, expected.data(), expected.size() / size_t(info.audioChannels), info.audioChannels, size_t(step) * 2);
	long off = 0;
	const size_t frames = expected.size() / size_t(info.audioChannels);
	for (size_t k = 0; k < frames && (start + k) * 2 + 1 < out.size(); ++k)
		for (int c = 0; c < 2; ++c)
			off += std::abs(out[(start + k) * 2 + c] - expected[k * info.audioChannels + (info.audioChannels == 2 ? c : 0)]) > 2;
	int64_t heard = 0;
	channel->played(heard);
	std::printf("movie: %zu sample frames decoded, %lld heard, %ld output values off; the sound started %zu frames in\n", frames, (long long)heard, off, start);
	check(int64_t(frames) == heard && heard == s.audioFrames && off == 0 && start <= size_t(2 * step + 64),
		"movie: the whole sound heard, mixed as the decoder gave it (direct channels, unit gain, +-2)");
	p.reset();
	channel.reset();
	audio.update();
	check(audio.getMovieChannelCount() == 0, "movie: the channel is gone with the movie");
	audio.closeDevice();
	audio.setLoopback(kRate);
	audio.openDevice();
}

/// (batch 42b) The device's movie channel with a flush that first waits 2 ms
/// (as one waiting for the refill thread's pump lock under load): a restart
/// whose flush can come after the decoder's first sound of the new
/// generation loses that sound in the real channel's generation check.
struct SlowFlushChannel : rtsmovie::AudioChannel
{
	std::shared_ptr<rtsmovie::AudioChannel> inner;
	explicit SlowFlushChannel(std::shared_ptr<rtsmovie::AudioChannel> c) : inner(std::move(c)) {}
	virtual int queue(uint32_t g, const int16_t *pcm, int frames) override { return inner->queue(g, pcm, frames); }
	virtual void flush(uint32_t g) override
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
		inner->flush(g);
	}
	virtual bool played(int64_t &frames) override { return inner->played(frames); }
	virtual int64_t pending() override { return inner->pending(); }
	virtual void setGain(float gain) override { inner->setGain(gain); }
	virtual void setPaused(bool paused) override { inner->setPaused(paused); }
	virtual int rate() const override { return inner->rate(); }
	virtual int channels() const override { return inner->channels(); }
};

/// The loudest output value of OUT from frame FROM on.
int loudest(const std::vector<Short> &out, size_t from)
{
	int m = 0;
	for (size_t i = from * 2; i < out.size(); ++i)
		m = std::max(m, std::abs(int(out[i])));
	return m;
}

/// (batch 42b) What a movie channel plays after a close, after the wrap of a
/// paused stream, and across restarts, on the loopback device at the movie's
/// rate.
void testMovieStops(OpenALAudioManager &audio, const std::string &file)
{
	std::ifstream f(file, std::ios::binary);
	std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
	std::string why;
	std::unique_ptr<rtsmovie::Playback> probe = rtsmovie::Playback::open(std::vector<uint8_t>(bytes), &why);
	if (!probe || !probe->info().hasAudio)
	{
		check(false, "movie: the fixture opens, with sound (" + why + ")");
		return;
	}
	const rtsmovie::Info info = probe->info();
	probe.reset();
	audio.closeDevice();
	audio.setLoopback(info.audioRate);
	audio.openDevice();
	const int step = info.audioRate / 100;
	// Mixes 10 ms steps, showing the frames due by the sound (Display's rule),
	// until the sound heard reaches SECONDS or the last frame is shown.
	auto playTo = [&](rtsmovie::Playback &p, rtsmovie::AudioChannel &channel, std::vector<Short> &out, double seconds) {
		for (int i = 0; i < 2000; ++i)
		{
			for (int w = 0; w < 200 && channel.pending() < step && !p.stats().ended; ++w)
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
			renderInto(audio, out, step);
			for (;;)
			{
				p.waitDecoded(p.frameIndex(), 50);
				if (!p.isFrameReady())
					break;
				p.frameDecompress();
				if (p.frameIndex() + 1 >= info.frameCount)
					return;
				p.frameNext();
			}
			int64_t heard = 0;
			channel.played(heard);
			if (double(heard) / info.audioRate >= seconds)
				return;
		}
	};
	// A movie closed mid-play (ESC in Zero Hour's campaign loading screen:
	// LoadScreen.cpp closes the stream and calls no TheAudio->update()):
	// nothing more is heard, though the channel's source lives on until the
	// device's next update.
	{
		std::shared_ptr<rtsmovie::AudioChannel> channel = audio.openMovieChannel(info.audioRate, info.audioChannels);
		std::unique_ptr<rtsmovie::Playback> p = rtsmovie::Playback::open(std::vector<uint8_t>(bytes), &why);
		p->attachAudio(channel);
		p->start(&why);
		std::vector<Short> out;
		playTo(*p, *channel, out, 1.0);
		const int before = loudest(out, out.size() / 2 - size_t(step));
		const int64_t queued = channel->pending();
		p.reset();
		const size_t closedAt = out.size() / 2;
		for (int i = 0; i < 100; ++i)
			renderInto(audio, out, step);
		const int after = loudest(out, closedAt + 256);
		std::printf("movie: closed at 1 s with %lld sample frames queued: loudest %d before, %d from 256 frames after the close\n", (long long)queued,
			before, after);
		check(before > 1000 && queued > step && after <= 2 && channel->pending() == 0 && audio.getMovieChannelCount() == 1,
			"movie: a closed movie's sound stops at the close (nothing mixed after it but the dither; its source deleted at the next update)");
		channel.reset();
		audio.update();
		check(audio.getMovieChannelCount() == 0, "movie: ... and then deleted");
	}
	// The wrap of a stream the engine then pauses (WindowVideoManager,
	// WINDOW_PLAY_MOVIE_SHOW_LAST_FRAME: frameNext after the last frame, no
	// call after it): the opening is decoded again, but not heard until the
	// engine asks for a frame.
	{
		std::shared_ptr<rtsmovie::AudioChannel> channel = audio.openMovieChannel(info.audioRate, info.audioChannels);
		std::unique_ptr<rtsmovie::Playback> p = rtsmovie::Playback::open(std::vector<uint8_t>(bytes), &why);
		p->attachAudio(channel);
		p->start(&why);
		std::vector<Short> out;
		playTo(*p, *channel, out, 1000.0);
		const bool last = p->frameIndex() == info.frameCount - 1;
		p->frameNext();	// the wrap
		const size_t wrapAt = out.size() / 2;
		for (int i = 0; i < 150; ++i)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
			renderInto(audio, out, step);
		}
		const int paused = loudest(out, wrapAt + 256);
		const int64_t queued = channel->pending();
		p->isFrameReady();	// the engine asks again (a looping window)
		const size_t askAt = out.size() / 2;
		for (int i = 0; i < 50; ++i)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
			renderInto(audio, out, step);
		}
		const int resumed = loudest(out, askAt);
		const rtsmovie::Stats st = p->stats();
		std::printf("movie: after the wrap (from index %d) 1.5 s mixed with %lld sample frames queued: loudest %d; after the next isFrameReady %d "
			"(restarts %d, decoded %d, sound %lld frames, %lld refused)\n", last ? info.frameCount - 1 : -1, (long long)queued, paused, resumed,
			st.restarts, st.decoded, (long long)st.audioFrames, (long long)st.audioDropped);
		check(last && p->frameIndex() == 0 && queued > step && paused <= 2 && resumed > 1000,
			"movie: after the wrap a paused stream plays nothing of its opening; asked for a frame, it plays");
		p.reset();
		channel.reset();
		audio.update();
	}
	// 300 frameGoto(1) at random moments of the playing (batch 42's restart
	// flushed the channel after releasing its lock: the decoder's first sound
	// of the new generation could come first and be refused, 219 of 300 in
	// the review under load), the channel's flush slowed by 2 ms (the window
	// a loaded machine opens, made certain): none of the new generation's
	// sound refused.
	{
		std::shared_ptr<rtsmovie::AudioChannel> real = audio.openMovieChannel(info.audioRate, info.audioChannels);
		std::shared_ptr<rtsmovie::AudioChannel> channel = std::make_shared<SlowFlushChannel>(real);
		std::unique_ptr<rtsmovie::Playback> p = rtsmovie::Playback::open(std::vector<uint8_t>(bytes), &why);
		p->attachAudio(channel);
		p->start(&why);
		std::mt19937 rng(77);
		std::vector<Short> out;
		int lost = 0, silent = 0;
		for (int round = 0; round < 300; ++round)
		{
			// Played a while (the decoder busy, the output mixing, the
			// refill thread servicing the channel under the pump's lock),
			// then restarted at a random moment.
			out.clear();
			playTo(*p, *channel, out, 0.02 + 0.01 * double(rng() % 30));
			std::this_thread::sleep_for(std::chrono::microseconds(rng() % 3000));
			p->frameGoto(1);
			p->isFrameReady();
			bool some = false;
			for (int w = 0; w < 2000 && !some; ++w)
			{
				some = p->stats().audioFrames > 0;
				if (!some)
					std::this_thread::sleep_for(std::chrono::microseconds(200));
			}
			silent += !some;
			lost += p->stats().audioDropped > 0;
		}
		std::printf("movie: 300 restarts: %d lost the start of their sound, %d decoded none\n", lost, silent);
		check(lost == 0 && silent == 0, "movie: 300 frameGoto(1) at random moments: the channel takes each restart's sound from its first sample");
		p.reset();
		channel.reset();
		real.reset();
		audio.update();
	}
	audio.closeDevice();
	audio.setLoopback(kRate);
	audio.openDevice();
}
#endif

void testNoAudio()
{
	// -noaudio (GlobalData::m_audioOn false): no device is opened.
	const Bool saved = TheWritableGlobalData->m_audioOn;
	TheWritableGlobalData->m_audioOn = FALSE;
	{
		OpenALAudioManager silent;
		silent.openDevice();
		check(silent.getDevice() == nullptr, "-noaudio opens no OpenAL device");
	}
	TheWritableGlobalData->m_audioOn = saved;
}

std::string wavePath(const char *folder, const char *name)
{
	return std::string("Data\\Audio\\") + folder + "\\" + name;
}

const char kAudioSettings[] =
	"AudioSettings\r\n"
	"  AudioRoot = Data\\Audio\r\n"
	"  SoundsFolder = Sounds\r\n"
	"  MusicFolder = Tracks\r\n"
	"  StreamingFolder = Speech\r\n"
	"  SoundsExtension = wav\r\n"
	"  SampleCount2D = 4\r\n"
	"  SampleCount3D = 4\r\n"
	"  StreamCount = 3\r\n"
	"  MinSampleVolume = 1%\r\n"
	"  GlobalMinRange = 50\r\n"
	"  GlobalMaxRange = 2000\r\n"
	"  TimeToFadeAudio = 300\r\n"
	"  AudioFootprintInBytes = 150000\r\n"
	"End\r\n";

const char kSoundEffects[] =
	"AudioEvent NativeClick\r\n  Sounds = nclick\r\n  Type = UI EVERYONE\r\n  Priority = HIGH\r\n  Volume = 50%\r\nEnd\r\n"
	"AudioEvent NativeAdpcm\r\n  Sounds = nadpcm\r\nEnd\r\n"
	"AudioEvent NativeStereo\r\n  Sounds = nstereo\r\nEnd\r\n"
	"AudioEvent NativeWorld\r\n  Sounds = nworld\r\n  Type = WORLD EVERYONE\r\n  Priority = CRITICAL\r\n  MinRange = 50\r\n  MaxRange = 2000\r\nEnd\r\n"
	"AudioEvent NativeStereoWorld\r\n  Sounds = nstereo\r\n  Type = WORLD EVERYONE\r\n  Priority = CRITICAL\r\nEnd\r\n"
	"AudioEvent NativeLong\r\n  Sounds = nlong\r\nEnd\r\n"
	"AudioEvent NativeWorldLong\r\n  Sounds = nlong\r\n  Type = WORLD EVERYONE\r\n  Priority = CRITICAL\r\n  MinRange = 50\r\n  MaxRange = 2000\r\nEnd\r\n"
	"AudioEvent NativeLoop\r\n  Sounds = nshort\r\n  Control = LOOP\r\n  LoopCount = 3\r\nEnd\r\n"
	"AudioEvent NativeLoopForever\r\n  Sounds = nshort\r\n  Control = LOOP\r\n  LoopCount = 0\r\nEnd\r\n"
	"AudioEvent NativeAttackDecay\r\n  Attack = natt\r\n  Sounds = nshort\r\n  Decay = ndec\r\nEnd\r\n"
	"AudioEvent NativeLimited\r\n  Sounds = nshort\r\n  Limit = 2\r\nEnd\r\n"
	"AudioEvent NativeLowForever\r\n  Sounds = nshort\r\n  Control = LOOP\r\n  LoopCount = 0\r\n  Priority = LOWEST\r\nEnd\r\n"
	"AudioEvent NativeLowest\r\n  Sounds = nshort\r\n  Priority = LOWEST\r\nEnd\r\n"
	"AudioEvent NativeHigh\r\n  Sounds = nlong\r\n  Priority = HIGH\r\nEnd\r\n"
	"AudioEvent NativeBig\r\n  Sounds = nbig\r\nEnd\r\n"
	"AudioEvent NativeHuge\r\n  Sounds = nhuge\r\nEnd\r\n"
	"AudioEvent NativeMissing\r\n  Sounds = nmissing\r\nEnd\r\n"
	"AudioEvent NativeLevelBase\r\n  Sounds = nlevel\r\n  Control = LOOP\r\n  LoopCount = 0\r\n  Priority = LOW\r\nEnd\r\n"
	"AudioEvent NativeEvictPortions\r\n  Attack = nevict1\r\n  Sounds = nevict2\r\n  Decay = nevict3\r\nEnd\r\n"
	"AudioEvent NativeDelayedLoop\r\n  Sounds = nshort\r\n  Control = LOOP\r\n  LoopCount = 2\r\n  Delay = 200 200\r\nEnd\r\n"
	"AudioEvent NativePitched2D\r\n  Sounds = nworld\r\n  PitchShift = 50 50\r\nEnd\r\n"
	"AudioEvent NativePitched3D\r\n  Sounds = nworld\r\n  Type = WORLD EVERYONE\r\n  Priority = CRITICAL\r\n  MinRange = 50\r\n"
	"  MaxRange = 2000\r\n  PitchShift = 50 50\r\nEnd\r\n"
	"AudioEvent NativeBigHigh\r\n  Sounds = nbig\r\n  Priority = HIGH\r\nEnd\r\n";

int run(const char *mp3Path, bool loopbackOnly, const std::string &moviePath, bool movieOnly)
{
	std::ifstream in(mp3Path, std::ios::binary);
	std::stringstream mp3Data;
	mp3Data << in.rdbuf();
	const std::string mp3 = mp3Data.str();
	check(mp3.size() > 1000, "the MP3 fixture is read");

	if (!movieOnly)
	{
		testDecoders(mp3);
		testMalformedSizes(mp3);
		testMutations(mp3);
	}

	headless::Fixture fixture("openal_audio");
	// The sounds in an archive, as the game's (mono 22050 Hz unless named otherwise).
	std::vector<short> unused;
	std::vector<std::pair<std::string, std::string> > archive;
	archive.push_back({ wavePath("Sounds", "nclick.wav"), pcm16Wave(sine(5513, 1, 440.0, kRate), 1, kRate) });
	archive.push_back({ wavePath("Sounds", "nadpcm.wav"), adpcmWave(sine(11025, 1, 330.0, kRate, 15000.0), 1, kRate, 512, unused, true) });
	archive.push_back({ wavePath("Sounds", "nstereo.wav"), pcm16Wave(sine(5513, 2, 220.0, kRate), 2, kRate) });
	archive.push_back({ wavePath("Sounds", "nworld.wav"), pcm16Wave(sine(22050, 1, 500.0, kRate), 1, kRate) });
	archive.push_back({ wavePath("Sounds", "nlong.wav"), pcm16Wave(sine(22050 * 2, 1, 600.0, kRate), 1, kRate) });
	archive.push_back({ wavePath("Sounds", "nshort.wav"), pcm16Wave(sine(2205, 1, 700.0, kRate), 1, kRate) });
	archive.push_back({ wavePath("Sounds", "natt.wav"), pcm16Wave(sine(2205, 1, 800.0, kRate), 1, kRate) });
	archive.push_back({ wavePath("Sounds", "ndec.wav"), pcm16Wave(sine(2205, 1, 900.0, kRate), 1, kRate) });
	archive.push_back({ wavePath("Sounds", "nbig.wav"), pcm16Wave(sine(55125, 1, 250.0, kRate), 1, kRate) });
	archive.push_back({ wavePath("Sounds", "nlevel.wav"), pcm16Wave(sine(22050, 1, 450.0, kRate), 1, kRate) });
	for (const char *name : { "nevict1.wav", "nevict2.wav", "nevict3.wav" })
		archive.push_back({ wavePath("Sounds", name), pcm16Wave(sine(2205, 1, 640.0, kRate), 1, kRate) });
	archive.push_back({ wavePath("Sounds", "nhuge.wav"), pcm16Wave(sine(88200, 1, 250.0, kRate), 1, kRate) });
	archive.push_back({ wavePath("Tracks", "tone.mp3"), mp3 });
	archive.push_back({ wavePath("Tracks", "tone2.wav"), pcm16Wave(sine(11025, 1, 523.0, kRate), 1, kRate) });
	archive.push_back({ wavePath("Speech", "nspeech.wav"), pcm16Wave(sine(6615, 1, 350.0, kRate), 1, kRate) });
	archive.push_back({ wavePath("Speech", "nspeechlong.wav"), pcm16Wave(sine(88200, 1, 370.0, kRate), 1, kRate) });
	archive.push_back({ wavePath("Tracks", "tshort.wav"), pcm16Wave(sine(1000, 1, 441.0, kRate), 1, kRate) });
	fixture.writeBig("AudioNative.big", archive);
	fixture.writeFile("Data/INI/AudioSettings.ini", kAudioSettings);
	fixture.writeFile("Data/INI/Default/SoundEffects.ini",
		"AudioEvent DefaultSoundEffect\r\n  Volume = 100%\r\n  Priority = NORMAL\r\n  Type = UI EVERYONE\r\nEnd\r\n");
	fixture.writeFile("Data/INI/SoundEffects.ini", kSoundEffects);
	fixture.writeFile("Data/INI/Default/Music.ini", "MusicTrack DefaultMusicTrack\r\n  Volume = 100%\r\nEnd\r\n");
	fixture.writeFile("Data/INI/Music.ini",
		"MusicTrack NativeTrack\r\n  Filename = tone.mp3\r\nEnd\r\nMusicTrack NativeTrack2\r\n  Filename = tone2.wav\r\nEnd\r\n"
		"MusicTrack NativeShortTrack\r\n  Filename = tshort.wav\r\nEnd\r\n");
	fixture.writeFile("Data/INI/Default/Speech.ini", "; none\r\n");
	fixture.writeFile("Data/INI/Speech.ini",
		"DialogEvent NativeSpeech\r\n  Filename = nspeech.wav\r\n  Volume = 100%\r\n  Type = UI EVERYONE\r\nEnd\r\n"
		"DialogEvent NativeLongSpeech\r\n  Filename = nspeechlong.wav\r\n  Volume = 100%\r\n  Type = UI EVERYONE\r\nEnd\r\n");
	fixture.writeFile("Data/INI/Default/Voice.ini", "; none\r\n");
	fixture.writeFile("Data/INI/Voice.ini", "; none\r\n");
	fixture.writeFile("Data/INI/MiscAudio.ini", "MiscAudio\r\nEnd\r\n");

	headless::Startup startup;
	startup.initMemory();
	std::vector<std::string> args = { "native_openal_audio_test", "-setCwd", fixture.root() };
	std::vector<char *> argv;
	for (std::string &arg : args)
		argv.push_back(&arg[0]);
	startup.parseCommandLineForStartup(int(argv.size()), argv.data());
	startup.initFileSystems();

	if (!movieOnly)
		testNoAudio();

	// GameEngine::init's TheAudio, with this device.
	OpenALAudioManager *audio = NEW OpenALAudioManager;
	audio->setLoopback(kRate);
	TheAudio = audio;
	TheSubsystemList->initSubsystem(TheAudio, "TheAudio");
	if (!movieOnly)
	{
		testManager(*audio);
		testCacheAcrossReset(*audio);
		testPauseEndedSound(*audio);
		testEvictionOfAttachedBuffer(*audio);
		testMusicPasses(*audio);
		testPitchShift(*audio);
		testDelayedLoop(*audio);
		testStalledUpdate(*audio);
	}
	testMovieChannel(*audio);
#if defined(RTS_HAVE_FFMPEG_VIDEO)
	if (!moviePath.empty())
	{
		testMovieSync(*audio, moviePath);
		testMovieStops(*audio, moviePath);
	}
#endif
	if (!loopbackOnly && !movieOnly)
		testNullDevice(*audio);

	startup.shutdownFileSystems();	// deletes TheAudio with the subsystems
	startup.shutdownMemory();
	return s_failures;
}

} // namespace

int main(int argc, char **argv)
{
	if (argc < 2)
	{
		std::printf("usage: native_openal_audio_test MP3_FIXTURE [--loopback-only] [--movie zh:FILE|FILE]\n");
		return 2;
	}
	bool loopbackOnly = false;
	std::string movie;
	for (int i = 2; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "--loopback-only") == 0)
			loopbackOnly = true;
		else if (std::strcmp(argv[i], "--movie") == 0 && i + 1 < argc)
			movie = argv[++i];
	}
	// (batch 42) --movie: only the movie channel's tests and the sync over a
	// retail Bink file, read only ("zh:" relative to the Zero Hour install).
	if (!movie.empty())
	{
#if !defined(RTS_HAVE_FFMPEG_VIDEO)
		std::printf("SKIP: --movie needs a build with RTS_BUILD_FFMPEG_VIDEO\n");
		return 77;
#endif
		if (movie.compare(0, 3, "zh:") == 0)
		{
			const char *env = std::getenv("RTS_RETAIL_ZH_DIR");
			const char *home = std::getenv("HOME");
			movie = (env && *env ? std::string(env) : std::string(home ? home : "") + "/.local/share/Steam/steamapps/common/Command & Conquer Generals - Zero Hour") +
				"/" + movie.substr(3);
		}
		std::ifstream probe(movie, std::ios::binary);
		if (!probe)
		{
			std::printf("SKIP: no movie at '%s' (the retail install; RTS_RETAIL_ZH_DIR)\n", movie.c_str());
			return 77;
		}
	}
	const int failures = run(argv[1], loopbackOnly, movie, !movie.empty());
	std::printf("%s (%d failure(s))\n", failures == 0 ? "PASS" : "FAIL", failures);
	return failures == 0 ? 0 : 1;
}
