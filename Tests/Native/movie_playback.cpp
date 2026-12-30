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

// The native movie player's engine-free part (batch 42; MoviePlayback.h)
// over the retail Bink files (read only):
//
//   native_movie_playback_test retail GAME TABLE
//       every movie of the install (RTS_RETAIL_ZH_DIR / RTS_RETAIL_GENERALS_DIR,
//       else Steam's default library) against TABLE
//       (Data/retail_movies_<game>.tsv; tools/movie_reference.py: ffprobe's
//       and ffmpeg's own decode), FFmpeg's SIMD off in both (batch 45b:
//       av_force_cpu_flags(0) here, -cpuflags 0 there; Bink audio's float
//       transform and swresample's conversion to s16 round otherwise in each
//       SIMD path, AVX, AVX2 and NEON alike, so a table made with them held
//       on one kind of CPU only; FFmpeg's C code decodes the same on x86-64
//       and aarch64, the pictures the same as with SIMD): the header (size, rate, frame count, sound
//       tracks), every frame decoded in order through the decoder thread to
//       the last one (the clock a test clock at each frame's time), the
//       adler32 of the first, middle and last frame's planes and their
//       brightest luma as ffmpeg's, the sound's sample frames and adler32 as
//       ffmpeg's s16 output, its length against the pictures', the wrap to
//       frame 0 after the last (frame 0 again), the first, middle and last
//       frame converted to X8R8G8B8 as ffmpeg's swscale converts them to
//       BGRA (batch 45c: the adler32 of the 32-bit picture, the conversion's
//       own reference; the planes' digests above are before it). Then each
//       movie with sound once more with FFmpeg's SIMD on (the decode the
//       game plays; batch 45c): the same number of sample frames, every
//       sample within 1 of the C code's.
//   native_movie_playback_test faults FILE
//       FILE a Bink with sound: an empty and every truncated copy at chosen
//       lengths and corrupted copies (seeded) open or are refused, and those
//       that open play to their end in the engine's two loops (Display::update's
//       and the loading screens' "while (frameIndex() < frameCount() - 1)")
//       within a bound, no crash; damaged header fields refused; the clock
//       (the sound's, the stall and end fallbacks, frames skipped when late),
//       frameGoto, the wrap, the four pixel formats and their bounds.
//   native_movie_playback_test inject FILE
//       each of the open's FFmpeg allocations failed in turn (the library's
//       hook), the conversion's, and each C++ allocation of open + start +
//       frames + close (alloc_inject.h): refused cleanly or played, nothing
//       left (LeakSanitizer and alloc_inject::live).
//   native_movie_playback_test threads FILE
//       the decoder thread against a consumer on the wall clock and a sound
//       output draining the channel on a thread of its own, with restarts,
//       wraps and closes mid-play (ThreadSanitizer: label thread).
//   native_movie_playback_test restarts FILE
//       (batch 42b) 300 frameGoto(1) at random moments while the decoder
//       decodes: the next frame is frame 0 as decoded in order (a picture of
//       the generation before never queued after it); 300 restarts against
//       a channel whose flush is slow: none of the new generation's sound
//       refused (the flush comes before the decoder sees the generation);
//       label thread.
//   native_movie_playback_test loadscreens GENERALS_FILE ZH_FILE
//       (batch 42b) the loading screens' loops (LoadScreen.cpp) over
//       Generals' USA01_Final_00s.bik and Zero Hour's GC_Background.bik with
//       loop passes of 16.7, 33, 40 and 50 ms and a 3 s stall, the sound on
//       a channel playing by the test clock: Stepping::Exact shows every
//       frame number the engine acts on, in order, with picture and sound
//       at most kMaxLagMicros (and a pass) apart; Stepping::Clock at 50 ms
//       misses some (the probe sees a skip).
// Exit 77 without the install or the file (a message says which).

#include "NativeVideoDevice/MoviePlayback.h"

#include "alloc_inject.h"

extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/adler32.h>
#include <libavutil/cpu.h>
}

#include <algorithm>
#include <atomic>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <iterator>
#include <mutex>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace
{

int s_failures = 0;

void check(bool ok, const std::string &what)
{
	std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok)
		++s_failures;
}

std::string fmt(const char *format, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char *format, ...)
{
	char buf[2048];
	va_list args;
	va_start(args, format);
	std::vsnprintf(buf, sizeof(buf), format, args);
	va_end(args);
	return buf;
}

bool readFile(const std::string &path, std::vector<uint8_t> &out)
{
	std::ifstream f(path, std::ios::binary);
	if (!f)
		return false;
	out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
	return true;
}

struct ManualClock : rtsmovie::Clock
{
	int64_t t = 0;
	virtual int64_t now() override { return t; }
};

/// A sound output the test controls: it keeps what it is given (of the
/// current generation); played() answers HEARD while LIVE.
struct CaptureChannel : rtsmovie::AudioChannel
{
	std::mutex lock;
	std::vector<int16_t> pcm;
	uint32_t gen = 0;
	int64_t heard = 0;
	bool live = false;
	int r, c;
	size_t capacity = SIZE_MAX;
	bool paused = false;		///< what setPaused said last
	int flushes = 0;
	int flushDelayMicros = 0;	///< a slow flush (batch 42b: the restart's race)
	CaptureChannel(int rate_, int channels_) : r(rate_), c(channels_) {}
	virtual int queue(uint32_t g, const int16_t *data, int frames) override
	{
		std::lock_guard<std::mutex> l(lock);
		if (g != gen)
			return 0;
		const size_t room = capacity == SIZE_MAX ? size_t(frames) : std::min(size_t(frames), capacity - pcm.size() / size_t(c));
		pcm.insert(pcm.end(), data, data + room * size_t(c));
		return int(room);
	}
	virtual void flush(uint32_t g) override
	{
		if (flushDelayMicros > 0)
			std::this_thread::sleep_for(std::chrono::microseconds(flushDelayMicros));
		std::lock_guard<std::mutex> l(lock);
		gen = g;
		pcm.clear();
		heard = 0;
		++flushes;
	}
	virtual bool played(int64_t &frames) override
	{
		std::lock_guard<std::mutex> l(lock);
		frames = heard;
		return live;
	}
	virtual int64_t pending() override
	{
		std::lock_guard<std::mutex> l(lock);
		return int64_t(pcm.size() / size_t(c)) - heard;
	}
	virtual void setGain(float) override {}
	virtual void setPaused(bool p) override
	{
		std::lock_guard<std::mutex> l(lock);
		paused = p;
	}
	virtual int rate() const override { return r; }
	virtual int channels() const override { return c; }
	size_t frames()
	{
		std::lock_guard<std::mutex> l(lock);
		return pcm.size() / size_t(c);
	}
};

/// The time of frame K (MoviePlayback's own rounding: the clock reaches it there).
int64_t frameTime(const rtsmovie::Info &info, int k)
{
	return (int64_t(k) * 1000000 * info.fpsDen + info.fpsNum - 1) / info.fpsNum;
}

/// The frame whose time the clock at MICROS has reached.
int frameTimeIndex(const rtsmovie::Info &info, int64_t micros)
{
	return int(micros * info.fpsNum / (int64_t(1000000) * info.fpsDen));
}

std::string installOf(const std::string &game)
{
	const char *env = std::getenv(game == "zh" ? "RTS_RETAIL_ZH_DIR" : "RTS_RETAIL_GENERALS_DIR");
	if (env && *env)
		return env;
	const char *home = std::getenv("HOME");
	return std::string(home ? home : "") + "/.local/share/Steam/steamapps/common/" +
		(game == "zh" ? "Command & Conquer Generals - Zero Hour" : "Command and Conquer Generals");
}

std::vector<std::string> split(const std::string &line)
{
	std::vector<std::string> out;
	std::stringstream ss(line);
	std::string field;
	while (std::getline(ss, field, '\t'))
		out.push_back(field);
	return out;
}

std::string hex(uint32_t v)
{
	return fmt("0x%08x", v);
}

/// Waits for the current frame (the decoder thread), at most 10 s; whether it is ready.
bool readyNow(rtsmovie::Playback &p)
{
	for (int i = 0; i < 1000; ++i)
	{
		if (p.isFrameReady())
			return true;
		p.waitDecoded(p.frameIndex(), 10);
	}
	return p.isFrameReady();
}

//-------------------------------------------------------------------------------------------------
// retail

/// The SIMD sound decode's tally over the movies (batch 45c).
struct SimdTally
{
	int movies = 0;
	long long samples = 0, differ = 0;
	int worst = 0;
	std::string worstName;
};

/// The movie at PATH once more with FFmpeg's SIMD on (the CPU's flags, as the
/// game runs; the C code's again after): its sound must have C_PCM's sample
/// frames exactly and every sample within 1 of C_PCM's (Bink audio's float
/// transform and swresample's s16 conversion round in their SIMD code where
/// the C code rounds otherwise: 1 LSB in a few samples, batch 45b's review).
void simdSound(const std::string &rel, const std::string &path, const std::vector<int16_t> &cPcm, SimdTally &tally)
{
	std::vector<uint8_t> bytes;
	if (!readFile(path, bytes))
	{
		check(false, rel + ": read again for the SIMD decode");
		return;
	}
	av_force_cpu_flags(-1);
	std::string why;
	std::unique_ptr<rtsmovie::Playback> p = rtsmovie::Playback::open(std::move(bytes), &why);
	std::vector<int16_t> pcm;
	rtsmovie::Stats s = {};
	bool readyAll = true;
	if (p)
	{
		const rtsmovie::Info &info = p->info();
		ManualClock clock;
		p->setClock(&clock);
		std::shared_ptr<CaptureChannel> sink = std::make_shared<CaptureChannel>(info.audioRate, info.audioChannels);
		p->attachAudio(sink);
		if (p->start(&why))
		{
			for (int k = 0; k < info.frameCount && readyAll; ++k)
			{
				clock.t = frameTime(info, k);
				readyAll = readyNow(*p);
				p->frameDecompress();
				if (k < info.frameCount - 1)
					p->frameNext();
			}
			p->waitDecoded(info.frameCount, 10000);
			s = p->stats();
			std::lock_guard<std::mutex> l(sink->lock);
			pcm = sink->pcm;
		}
		p.reset();	// (its decoder thread joined before the flags change back)
	}
	av_force_cpu_flags(0);
	long long differ = 0;
	int worst = 0;
	const bool same = pcm.size() == cPcm.size();
	for (size_t i = 0; same && i < pcm.size(); ++i)
	{
		const int d = std::abs(int(pcm[i]) - int(cPcm[i]));
		differ += d != 0;
		worst = std::max(worst, d);
	}
	check(readyAll && s.audioDropped == 0 && same && worst <= 1,
		fmt("%s: with FFmpeg's SIMD on, the sound has the C code's %zu samples (%zu) and each is within 1 of its (%lld differ, by at most %d)",
			rel.c_str(), cPcm.size(), pcm.size(), differ, worst));
	++tally.movies;
	tally.samples += (long long)pcm.size();
	tally.differ += differ;
	if (worst > tally.worst)
		tally.worst = worst, tally.worstName = rel;
}

int runRetail(const std::string &game, const std::string &table)
{
	const std::string install = installOf(game);
	std::ifstream t(table);
	if (!t)
	{
		std::printf("FAIL: cannot read %s\n", table.c_str());
		return 1;
	}
	std::ifstream probe(install + "/" + (game == "zh" ? "INIZH.big" : "INI.big"));
	if (!probe)
	{
		std::printf("SKIP: no retail %s install at '%s' (set %s)\n", game.c_str(), install.c_str(),
			game == "zh" ? "RTS_RETAIL_ZH_DIR" : "RTS_RETAIL_GENERALS_DIR");
		return 77;
	}
	// FFmpeg's C code (the table's): set before any codec or converter is made.
	av_force_cpu_flags(0);
	std::printf("FFmpeg's SIMD off (av_force_cpu_flags(0)), as the table's ffmpeg -cpuflags 0\n");
	// The SIMD pass's flags: some there must be (x86-64's SSE2 at least, arm64's NEON).
	av_force_cpu_flags(-1);
	const int simdFlags = av_get_cpu_flags();
	av_force_cpu_flags(0);
	check(simdFlags != 0 && av_get_cpu_flags() == 0, fmt("the CPU's FFmpeg flags 0x%x for the SIMD sound pass (C code's: 0)", unsigned(simdFlags)));
	SimdTally simd;
	std::string line;
	int movies = 0, totalFrames = 0;
	double worstAv = 0;
	std::string worstAvName;
	const auto start = std::chrono::steady_clock::now();
#if defined(__APPLE__) && defined(__aarch64__)
	// (Batch 53) The sound's digests of the ffmpeg program there, beside the
	// table: FFmpeg's C code, decoding in float, gives other last bits.
	std::map<std::string, std::vector<std::string>> localSound;
	{
		const std::string name = table.substr(0, table.find_last_of('/') + 1) + "retail_movies_audio_macos_arm64.tsv";
		std::ifstream sound(name);
		std::string row;
		while (std::getline(sound, row))
			if (!row.empty() && row[0] != '#')
			{
				const std::vector<std::string> s = split(row);
				if (s.size() == 4 && s[0] == game)
					localSound[s[1]] = s;
			}
		check(!localSound.empty(), fmt("%zu sound digests of this platform's ffmpeg in %s", localSound.size(), name.c_str()));
	}
#endif
	while (std::getline(t, line))
	{
		if (line.empty() || line[0] == '#')
			continue;
		std::vector<std::string> f = split(line);
#if defined(__APPLE__) && defined(__aarch64__)
		if (f.size() == 22 && localSound.count(f[0]) && localSound[f[0]][2] == f[17])
			f[18] = localSound[f[0]][3];
#endif
		if (f.size() != 22)
		{
			check(false, "a table row has 22 fields: " + line);
			continue;
		}
		const std::string &rel = f[0];
		const int width = std::stoi(f[2]), height = std::stoi(f[3]), fpsNum = std::stoi(f[4]), fpsDen = std::stoi(f[5]);
		const int header = std::stoi(f[6]), frames = std::stoi(f[7]);
		const int lumaFirst = std::stoi(f[11]), lumaMid = std::stoi(f[12]), lumaLast = std::stoi(f[13]);
		const int tracks = std::stoi(f[14]);
		std::vector<uint8_t> bytes;
		if (!readFile(install + "/" + rel, bytes))
		{
			check(false, rel + ": the table's file is in the install");
			continue;
		}
		++movies;
		check(std::to_string(bytes.size()) == f[1], fmt("%s: %zu bytes, as the table's %s", rel.c_str(), bytes.size(), f[1].c_str()));
		std::string why;
		std::unique_ptr<rtsmovie::Playback> p = rtsmovie::Playback::open(std::move(bytes), &why);
		if (!p)
		{
			check(false, rel + ": opens (" + why + ")");
			continue;
		}
		const rtsmovie::Info &info = p->info();
		const bool hasAudio = f[15] != "-";
		check(info.width == width && info.height == height && info.fpsNum == fpsNum && info.fpsDen == fpsDen && info.frameCount == header &&
				info.audioTracks == tracks && info.hasAudio == hasAudio &&
				(!hasAudio || (info.audioRate == std::stoi(f[15]) && info.audioChannels == std::stoi(f[16]))),
			fmt("%s: %dx%d, %d/%d frames a second, %d frames in the header, %d sound track(s) (%d Hz, %d channel(s)) as ffprobe's", rel.c_str(),
				info.width, info.height, info.fpsNum, info.fpsDen, info.frameCount, info.audioTracks, info.audioRate, info.audioChannels));
		ManualClock clock;
		p->setClock(&clock);
		std::shared_ptr<CaptureChannel> sink;
		if (info.hasAudio)
		{
			sink = std::make_shared<CaptureChannel>(info.audioRate, info.audioChannels);
			p->attachAudio(sink);
		}
		if (!p->start(&why))
		{
			check(false, rel + ": the decoder thread starts (" + why + ")");
			continue;
		}
		const int mid = frames / 2;
		std::vector<int16_t> cPcm;
		uint32_t adler[3] = {}, bgraAdler[3] = {};
		bool converted = true;
		std::vector<uint8_t> bgra(size_t(info.width) * info.height * 4, 0);
		int luma[3] = { -1, -1, -1 };
		bool inOrder = true, readyAll = true;
		for (int k = 0; k < info.frameCount; ++k)
		{
			clock.t = frameTime(info, k);
			if (!readyNow(*p))
			{
				readyAll = false;
				break;
			}
			p->frameDecompress();
			if (p->currentFrame() != k || p->frameIndex() != k)
				inOrder = false;
			const int slot = k == 0 ? 0 : k == mid ? 1 : k == frames - 1 ? 2 : -1;
			int index = -1, maxLuma = 0;
			uint32_t a = 0;
			if (slot >= 0)
			{
				if (!p->currentDigest(index, a, maxLuma) || index != k)
					inOrder = false;
				adler[slot] = a;
				luma[slot] = maxLuma;
				// The game's format (rows packed: the adler32 of the rows is the buffer's).
				std::fill(bgra.begin(), bgra.end(), 0);
				converted = p->render(bgra.data(), info.width * 4, rtsmovie::PixelFormat::X8R8G8B8, 0, 0, info.width, info.height) && converted;
				bgraAdler[slot] = uint32_t(av_adler32_update(1, bgra.data(), bgra.size()));
			}
			if (k < info.frameCount - 1)
				p->frameNext();
		}
		// (The decoder reads on after the last picture: the sound's last
		// packets, the end of the data. Its stats once it is there.)
		p->waitDecoded(info.frameCount, 10000);
		const rtsmovie::Stats s = p->stats();
		check(readyAll && inOrder && s.decoded == frames && s.ended && !s.endedEarly && s.skipped == 0,
			fmt("%s: every frame decoded in order through the decoder thread (%d of %d, ready throughout %d, in order %d, ended %d, early %d, "
				"skipped %d, decode errors %d)", rel.c_str(), s.decoded, frames, int(readyAll), int(inOrder), int(s.ended), int(s.endedEarly),
				s.skipped, s.decodeErrors));
		check(hex(adler[0]) == f[8] && hex(adler[1]) == f[9] && hex(adler[2]) == f[10],
			fmt("%s: frames 0, %d and %d as ffmpeg's (adler32 %s %s %s; the table's %s %s %s)", rel.c_str(), mid, frames - 1,
				hex(adler[0]).c_str(), hex(adler[1]).c_str(), hex(adler[2]).c_str(), f[8].c_str(), f[9].c_str(), f[10].c_str()));
		check(converted && hex(bgraAdler[0]) == f[19] && hex(bgraAdler[1]) == f[20] && hex(bgraAdler[2]) == f[21],
			fmt("%s: frames 0, %d and %d converted to X8R8G8B8 as ffmpeg's BGRA (adler32 %s %s %s; the table's %s %s %s)", rel.c_str(), mid,
				frames - 1, hex(bgraAdler[0]).c_str(), hex(bgraAdler[1]).c_str(), hex(bgraAdler[2]).c_str(), f[19].c_str(), f[20].c_str(),
				f[21].c_str()));
		check(luma[0] == lumaFirst && luma[1] == lumaMid && luma[2] == lumaLast && std::max(std::max(luma[0], luma[1]), luma[2]) > 40,
			fmt("%s: brightest luma %d %d %d as ffmpeg's (%d %d %d), not all black", rel.c_str(), luma[0], luma[1], luma[2], lumaFirst, lumaMid,
				lumaLast));
		if (hasAudio)
		{
			const int64_t want = std::stoll(f[17]);
			const double av = double(s.audioFrames) / info.audioRate - double(frames) * info.fpsDen / info.fpsNum;
			if (std::fabs(av) > std::fabs(worstAv))
				worstAv = av, worstAvName = rel;
			check(s.audioFrames == want && hex(s.audioDigest) == f[18] && int64_t(sink->frames()) == want && s.audioDropped == 0,
				fmt("%s: the sound decoded whole as ffmpeg's s16 (%lld sample frames, the table's %lld, the channel got %zu; adler32 %s, the "
					"table's %s)", rel.c_str(), (long long)s.audioFrames, (long long)want, sink->frames(), hex(s.audioDigest).c_str(),
					f[18].c_str()));
			check(std::fabs(av) <= 0.1, fmt("%s: the sound is as long as the pictures (%+.4f s)", rel.c_str(), av));
			// The C code's samples, for the SIMD decode below (the wrap's restart flushes the channel).
			std::lock_guard<std::mutex> l(sink->lock);
			cPcm = sink->pcm;
		}
		// The wrap (BinkNextFrame after the last frame): frame 0 again (the
		// clock starts over at the wall time it is).
		p->frameNext();
		bool wrapped = p->frameIndex() == 0 && readyNow(*p);
		p->frameDecompress();
		int index = -1, maxLuma = 0;
		uint32_t a = 0;
		wrapped = wrapped && p->currentDigest(index, a, maxLuma) && index == 0 && hex(a) == f[8] && p->stats().restarts == 1;
		check(wrapped, fmt("%s: after the last frame frameNext wraps to frame 0, decoded again (frame %d, index %d, adler %s, restarts %d)",
			rel.c_str(), p->frameIndex(), index, hex(a).c_str(), p->stats().restarts));
		totalFrames += frames;
		std::printf("movie: %s %dx%d %d frames%s\n", rel.c_str(), info.width, info.height, frames, hasAudio ? ", sound" : "");
		p.reset();	// (info is its own: not used after this)
		if (hasAudio)
			simdSound(rel, install + "/" + rel, cPcm, simd);
	}
	const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
	std::printf("retail %s: %d movie(s), %d frames decoded in %.1f s; the largest sound-to-pictures difference %+.4f s (%s)\n", game.c_str(),
		movies, totalFrames, seconds, worstAv, worstAvName.c_str());
	std::printf("retail %s, SIMD on (flags 0x%x): %d movie(s) with sound, %lld samples, %lld differ from the C code's (by at most %d%s%s)\n",
		game.c_str(), unsigned(simdFlags), simd.movies, simd.samples, simd.differ, simd.worst, simd.worstName.empty() ? "" : ", ",
		simd.worstName.c_str());
	check(movies > 0, "the install has movies");
	return s_failures == 0 ? 0 : 1;
}

//-------------------------------------------------------------------------------------------------
// faults

/// Display::update's loop over P (the clock a frame further each pass; the
/// decoder waited for), at most LIMIT passes: whether the movie stopped
/// (its last frame shown, as Display stops it).
bool displayLoop(rtsmovie::Playback &p, ManualClock &clock, int limit, int *passes = nullptr)
{
	const rtsmovie::Info &info = p.info();
	std::vector<uint8_t> buffer(size_t(info.width) * info.height * 4);
	for (int n = 0; n < limit; ++n)
	{
		clock.t += frameTime(info, 1);
		p.waitDecoded(p.frameIndex(), 50);
		if (!p.isFrameReady())
			continue;
		p.frameDecompress();
		p.render(buffer.data(), info.width * 4, rtsmovie::PixelFormat::X8R8G8B8, 0, 0, info.width, info.height);
		if (p.frameIndex() != p.frameCount() - 1)
			p.frameNext();
		else
		{
			if (passes)
				*passes = n + 1;
			return true;
		}
	}
	return false;
}

/// The loading screens' loop (LoadScreen.cpp, ScoreScreen's PlayMovieAndBlock).
bool blockingLoop(rtsmovie::Playback &p, ManualClock &clock, int limit)
{
	for (int n = 0; n < limit && p.frameIndex() < p.frameCount() - 1; ++n)
	{
		if (!p.isFrameReady())
		{
			clock.t += 1000;	// Sleep(1)
			p.waitDecoded(p.frameIndex(), 1);
			continue;
		}
		p.frameDecompress();
		p.frameNext();
	}
	return p.frameIndex() >= p.frameCount() - 1;
}

std::unique_ptr<rtsmovie::Playback> started(std::vector<uint8_t> bytes, ManualClock &clock, std::string *why = nullptr)
{
	std::string w;
	std::unique_ptr<rtsmovie::Playback> p = rtsmovie::Playback::open(std::move(bytes), why ? why : &w);
	if (!p)
		return p;
	p->setClock(&clock);
	if (!p->start(why ? why : &w))
		p.reset();
	return p;
}

int runFaults(const std::string &file)
{
	std::vector<uint8_t> movie;
	if (!readFile(file, movie))
	{
		std::printf("SKIP: no movie at '%s' (the retail install)\n", file.c_str());
		return 77;
	}
	ManualClock clock;
	std::string why;
	// The reference: every frame's digest in order, the whole sound, and the movie's facts.
	std::unique_ptr<rtsmovie::Playback> ref = rtsmovie::Playback::open(std::vector<uint8_t>(movie), &why);
	if (!ref)
	{
		check(false, "the fixture opens");
		return 1;
	}
	const rtsmovie::Info info = ref->info();
	std::shared_ptr<CaptureChannel> refSink = std::make_shared<CaptureChannel>(info.audioRate, std::max(1, info.audioChannels));
	ref->setClock(&clock);
	ref->attachAudio(refSink);
	ref->start(&why);
	std::vector<uint32_t> digests;
	for (int k = 0; k < info.frameCount; ++k)
	{
		clock.t = frameTime(info, k);
		readyNow(*ref);
		ref->frameDecompress();
		int index = 0, luma = 0;
		uint32_t a = 0;
		ref->currentDigest(index, a, luma);
		digests.push_back(a);
		if (k + 1 < info.frameCount)
			ref->frameNext();
	}
	ref->waitDecoded(info.frameCount, 10000);
	const rtsmovie::Stats refStats = ref->stats();
	std::vector<int16_t> refPcm;
	{
		std::lock_guard<std::mutex> l(refSink->lock);
		refPcm = refSink->pcm;
	}
	ref.reset();
	// Closed, its channel is flushed (batch 42b: nothing of a closed movie
	// is heard; the device would play what it held until its next update).
	check(refSink->flushes == 1 && refSink->frames() == 0, fmt("a closed movie's channel is flushed (%d flush(es), %zu frames kept)",
		refSink->flushes, refSink->frames()));
	check(info.hasAudio && info.frameCount > 60 && refStats.decoded == info.frameCount, fmt("the fixture: %d frames with sound (%d Hz)",
		info.frameCount, info.audioRate));

	// Empty and truncated files.
	{
		std::unique_ptr<rtsmovie::Playback> p = rtsmovie::Playback::open(std::vector<uint8_t>(), &why);
		check(!p && !why.empty(), "an empty file is refused (" + why + ")");
	}
	std::vector<size_t> lengths = { 1, 4, 8, 12, 16, 32, 44, 48, 64, 100, 500, 1000, 4096, movie.size() - 1 };
	for (int k = 1; k < 20; ++k)
		lengths.push_back(movie.size() * size_t(k) / 20);
	int refused = 0, played = 0, early = 0;
	for (size_t len : lengths)
	{
		clock.t = 0;
		std::vector<uint8_t> cut(movie.begin(), movie.begin() + std::min(len, movie.size()));
		std::unique_ptr<rtsmovie::Playback> p = started(cut, clock, &why);
		if (!p)
		{
			++refused;
			continue;
		}
		int passes = 0;
		const bool stopped = displayLoop(*p, clock, info.frameCount * 3, &passes);
		const rtsmovie::Stats s = p->stats();
		++played;
		early += s.endedEarly ? 1 : 0;
		check(stopped && p->frameIndex() == p->frameCount() - 1, fmt("a copy cut at %zu of %zu bytes plays to its end in Display's loop "
			"(%d frames decoded, ended early %d, %d passes)", len, movie.size(), s.decoded, int(s.endedEarly), passes));
		// Its end comes when its data ends, not after the header's remaining
		// frames' time (a frozen picture for as long as the header says).
		if (s.endedEarly && s.decoded < 40)
			check(passes < 75, fmt("... ending when its data does (%d passes for %d frames decoded, the header's %d)", passes, s.decoded,
				info.frameCount));
		if (len < movie.size() / 2)
			check(s.endedEarly, fmt("... and its data ended before the header's last frame (%zu bytes)", len));
		// The loading screens' loop ends too.
		clock.t = 0;
		std::unique_ptr<rtsmovie::Playback> q = started(cut, clock);
		check(q && blockingLoop(*q, clock, 200000), fmt("a copy cut at %zu bytes ends the loading screens' loop", len));
	}
	std::printf("truncated: %zu lengths, %d refused, %d played (%d ending early)\n", lengths.size(), refused, played, early);
	check(refused > 0 && played > 0 && early > 0, "some cut copies are refused (the header), others play what they hold");

	// Corrupted copies (bytes after the header changed): each opens or is
	// refused, and plays to its end within the bound.
	{
		std::mt19937 rng(42);
		int ok = 0, errors = 0;
		for (int seed = 0; seed < 60; ++seed)
		{
			std::vector<uint8_t> bad = movie;
			const int changes = 1 + int(rng() % 32);
			for (int i = 0; i < changes; ++i)
				bad[64 + rng() % (bad.size() - 64)] = uint8_t(rng());
			clock.t = 0;
			std::unique_ptr<rtsmovie::Playback> p = started(bad, clock);
			if (!p)
				continue;
			if (displayLoop(*p, clock, info.frameCount * 3))
				++ok;
			errors += p->stats().decodeErrors;
		}
		check(ok == 60, fmt("60 corrupted copies play to their end (%d did; %d decode errors met)", ok, errors));
	}
	// Damaged header fields (bink.c's header: "BIK?", size, frame count at 8,
	// largest frame, frame count again, width 20, height 24, rate 28 / 32).
	auto patched = [&](size_t at, uint32_t value) {
		std::vector<uint8_t> b = movie;
		std::memcpy(&b[at], &value, 4);
		return b;
	};
	{
		std::unique_ptr<rtsmovie::Playback> p = rtsmovie::Playback::open(patched(20, 0), &why);
		check(!p, "a width of 0 is refused (" + why + ")");
		p = rtsmovie::Playback::open(patched(24, 100000), &why);
		check(!p, "a height of 100000 is refused (" + why + ")");
		p = rtsmovie::Playback::open(patched(28, 0), &why);
		check(!p, "a frame rate of 0 is refused (" + why + ")");
		p = rtsmovie::Playback::open(patched(8, 0), &why);
		check(!p, "a frame count of 0 is refused (" + why + ")");
		std::vector<uint8_t> big = patched(8, 5000000);
		clock.t = 0;
		std::unique_ptr<rtsmovie::Playback> q = started(big, clock, &why);
		if (q)
		{
			const bool stopped = displayLoop(*q, clock, info.frameCount * 3);
			check(stopped && q->stats().endedEarly, fmt("a header claiming 5000000 frames plays its data, then ends (%d frames)", q->stats().decoded));
		}
		else
			check(true, "a header claiming 5000000 frames is refused (" + why + ")");
		std::vector<uint8_t> magic = movie;
		magic[0] = 'X';
		p = rtsmovie::Playback::open(std::move(magic), &why);
		check(!p, "a file that is not a Bink file is refused (" + why + ")");
	}

	// frameGoto back with the queue full and the decoder waiting for room:
	// the picture it waited with belongs to the generation before.
	{
		clock.t = 0;
		std::unique_ptr<rtsmovie::Playback> p = started(movie, clock);
		for (int k = 0; k <= 40; ++k)
		{
			clock.t = frameTime(info, k);
			readyNow(*p);
			p->frameDecompress();
			if (k < 40)
				p->frameNext();
		}
		p->frameNext();
		std::this_thread::sleep_for(std::chrono::milliseconds(300));	// the queue fills, the decoder waits
		p->frameGoto(11);	// (BinkGoto's numbering: frame 11 is index 10)
		const int64_t at = clock.t;
		clock.t = at;
		const bool ready = readyNow(*p);
		p->frameDecompress();
		int index = -1, luma = 0;
		uint32_t a = 0;
		p->currentDigest(index, a, luma);
		check(ready && index == 10 && a == digests[10], fmt("frameGoto(11) from frame 41 with the queue full: index 10 as in order (frame %d)", index));
		p->frameNext();
		clock.t = at + frameTime(info, 1);
		const bool next = readyNow(*p);
		p->frameDecompress();
		p->currentDigest(index, a, luma);
		check(next && index == 11 && a == digests[11], fmt("... then frame 11 (frame %d)", index));
	}

	// The clock: the sound's while it plays.
	{
		clock.t = 0;
		std::unique_ptr<rtsmovie::Playback> p = rtsmovie::Playback::open(std::vector<uint8_t>(movie), &why);
		std::shared_ptr<CaptureChannel> sink = std::make_shared<CaptureChannel>(info.audioRate, info.audioChannels);
		sink->live = true;
		p->setClock(&clock);
		p->attachAudio(sink);
		p->start(&why);
		readyNow(*p);
		p->frameDecompress();
		p->frameNext();
		p->waitDecoded(1, 2000);
		clock.t = 1500000;	// the wall clock ahead (under the stall limit): not the clock while the sound plays
		const bool waits = !p->isFrameReady() && p->stats().audioClock;
		{
			std::lock_guard<std::mutex> l(sink->lock);
			sink->heard = int64_t(info.audioRate) * info.fpsDen / info.fpsNum + 1;	// one frame's sound heard
		}
		const bool due = p->isFrameReady();
		check(waits && due, "with sound the clock is the sound heard: frame 1 waits for it whatever the wall clock, then is due");
		// Late: the sound reached frame 40 while frame 1 was shown: frameNext skips there.
		p->frameDecompress();
		{
			std::lock_guard<std::mutex> l(sink->lock);
			sink->heard = int64_t(40) * info.audioRate * info.fpsDen / info.fpsNum + 10;
		}
		p->frameNext();
		const rtsmovie::Stats s = p->stats();
		check(p->frameIndex() == 40 && s.skipped == 38, fmt("a late frame skips to the sound's (index %d, %d skipped)", p->frameIndex(), s.skipped));
		const bool ready40 = readyNow(*p);
		p->frameDecompress();
		int index = 0, luma = 0;
		uint32_t a = 0;
		p->currentDigest(index, a, luma);
		check(ready40 && index == 40 && a == digests[40], fmt("the frame skipped to is frame 40 as decoded in order (ready %d, frame %d)",
			int(ready40), index));
		// The sound's output stalls (heard stuck) for two seconds: the wall clock from there.
		const int64_t stuckAt = clock.t;
		p->isFrameReady();
		clock.t = stuckAt + 2100000;
		p->isFrameReady();
		const rtsmovie::Stats f = p->stats();
		const int64_t media = p->clockMicros();
		check(f.fallbacks == 1 && !f.audioClock && media >= frameTime(info, 40) && media < frameTime(info, 40) + 3000000,
			fmt("a stalled sound output: the wall clock from the sound's time (fallbacks %d, clock %.3f s)", f.fallbacks, media / 1e6));
	}
	// ... and its end: the decoder ended and the channel drained: the wall clock.
	{
		clock.t = 0;
		std::unique_ptr<rtsmovie::Playback> p = rtsmovie::Playback::open(std::vector<uint8_t>(movie), &why);
		std::shared_ptr<CaptureChannel> sink = std::make_shared<CaptureChannel>(info.audioRate, info.audioChannels);
		sink->live = true;
		p->setClock(&clock);
		p->attachAudio(sink);
		p->start(&why);
		// The sound heard along with the pictures, to its end.
		for (int k = 0; k < info.frameCount; ++k)
		{
			{
				std::lock_guard<std::mutex> l(sink->lock);
				sink->heard = std::min<int64_t>(int64_t(sink->pcm.size() / size_t(sink->c)),
					(frameTime(info, k) * info.audioRate + 999999) / 1000000);
			}
			if (!readyNow(*p))
				break;
			p->frameDecompress();
			if (k + 1 < info.frameCount)
				p->frameNext();
		}
		p->waitDecoded(info.frameCount, 5000);	// (the decoder at the data's end: the sound whole in the channel)
		{
			std::lock_guard<std::mutex> l(sink->lock);
			sink->heard = int64_t(sink->pcm.size() / size_t(sink->c));
		}
		p->clockMicros();
		check(p->stats().ended && p->stats().fallbacks == 1 && p->frameIndex() == info.frameCount - 1,
			fmt("the sound over, the clock goes on by the wall clock (fallbacks %d, frame %d)", p->stats().fallbacks, p->frameIndex()));
	}
	// frameGoto and the wrap.
	{
		clock.t = 0;
		std::unique_ptr<rtsmovie::Playback> p = rtsmovie::Playback::open(std::vector<uint8_t>(movie), &why);
		std::shared_ptr<CaptureChannel> sink = std::make_shared<CaptureChannel>(info.audioRate, info.audioChannels);
		p->setClock(&clock);
		p->attachAudio(sink);
		p->start(&why);
		readyNow(*p);
		p->frameDecompress();
		p->frameGoto(61);
		check(p->frameIndex() == 60 && p->stats().restarts == 1, "frameGoto(61): the current frame is index 60 (BinkGoto's numbering, from 1)");
		// (The clock restarts at frame 60's time, now.)
		const int64_t gotoAt = clock.t;
		auto at = [&](int k) { return gotoAt + frameTime(info, k) - frameTime(info, 60); };
		clock.t = at(60);
		const bool ready = readyNow(*p);
		p->frameDecompress();
		int index = 0, luma = 0;
		uint32_t a = 0;
		p->currentDigest(index, a, luma);
		check(ready && index == 60 && a == digests[60], "... decoded from the start, as in order (Bink seeks to the first frame only)");
		// Played on to the end (the decoder decodes ahead of what is taken only so far).
		for (int k = 61; k < info.frameCount; ++k)
		{
			clock.t = at(k);
			p->frameNext();
			readyNow(*p);
			p->frameDecompress();
		}
		p->waitDecoded(info.frameCount, 5000);
		const int64_t skipped = int64_t(60) * info.audioRate * info.fpsDen / info.fpsNum;
		const int64_t whole = refStats.audioFrames;
		const rtsmovie::Stats s = p->stats();
		check(s.audioFrames > 0 && std::llabs(s.audioFrames - (whole - skipped)) <= 1 && std::llabs(int64_t(sink->frames()) - s.audioFrames) == 0,
			fmt("... its sound from frame 60's time (%lld sample frames of %lld; %lld before it dropped)", (long long)s.audioFrames,
				(long long)whole, (long long)skipped));
		{
			// The samples themselves: the whole sound's from that frame on.
			std::lock_guard<std::mutex> l(sink->lock);
			const size_t ch = size_t(info.audioChannels), from = size_t(whole - s.audioFrames) * ch;
			const bool same = from <= refPcm.size() && refPcm.size() - from == sink->pcm.size() &&
				std::equal(sink->pcm.begin(), sink->pcm.end(), refPcm.begin() + std::ptrdiff_t(from));
			check(same, fmt("... sample for sample the whole sound's from sample frame %zu", from / ch));
		}
		check(p->frameIndex() == info.frameCount - 1 && p->stats().skipped == 0, "... to the last frame, none skipped");
		p->frameGoto(1000000);
		check(p->frameIndex() == info.frameCount - 1, "frameGoto past the end: the last frame (Generals' minimum-spec loading screen asks frameCount())");
		readyNow(*p);
		p->frameDecompress();
		p->currentDigest(index, a, luma);
		check(index == info.frameCount - 1 && a == digests.back(), "... decoded");
		p->frameNext();
		readyNow(*p);
		p->frameDecompress();
		p->currentDigest(index, a, luma);
		check(p->frameIndex() == 0 && index == 0 && a == digests[0] && p->stats().restarts == 3, fmt("the wrap after the last frame: frame 0 "
			"(restarts %d: the goto to 60, past the end, the wrap)", p->stats().restarts));
		// The pixel formats, offsets and bounds.
		const int w = info.width, h = info.height;
		std::vector<uint8_t> bgra(size_t(w) * h * 4), bgr(size_t(w) * h * 3), rgb565(size_t(w) * h * 2), rgb555(size_t(w) * h * 2);
		check(p->render(bgra.data(), w * 4, rtsmovie::PixelFormat::X8R8G8B8, 0, 0, w, h) &&
				p->render(bgr.data(), w * 3, rtsmovie::PixelFormat::R8G8B8, 0, 0, w, h) &&
				p->render(rgb565.data(), w * 2, rtsmovie::PixelFormat::R5G6B5, 0, 0, w, h) &&
				p->render(rgb555.data(), w * 2, rtsmovie::PixelFormat::X1R5G5B5, 0, 0, w, h),
			"frame 0 converted into the four formats");
		// Their bytes agree with one another: R8G8B8's B G R are X8R8G8B8's
		// (batch 45b: converted as X8R8G8B8, as swscale's arm64 24-bit
		// converter rounds otherwise), R5G6B5 and X1R5G5B5 the top bits of the
		// same values (within 1), alpha 255, X1 bit 0.
		long bad = 0, alpha = 0, top = 0, bgrDiffer = 0;
		for (size_t i = 0; i < size_t(w) * h; ++i)
		{
			const uint8_t *x = &bgra[i * 4], *y = &bgr[i * 3];
			bgrDiffer += x[0] != y[0] || x[1] != y[1] || x[2] != y[2];
			alpha += x[3] != 255;
			const unsigned v565 = rgb565[i * 2] | (rgb565[i * 2 + 1] << 8), v555 = rgb555[i * 2] | (rgb555[i * 2 + 1] << 8);
			bad += std::abs(int((v565 >> 11) & 31) - int(x[2] >> 3)) > 1 || std::abs(int((v565 >> 5) & 63) - int(x[1] >> 2)) > 1 ||
				std::abs(int(v565 & 31) - int(x[0] >> 3)) > 1;
			bad += std::abs(int((v555 >> 10) & 31) - int(x[2] >> 3)) > 1 || std::abs(int((v555 >> 5) & 31) - int(x[1] >> 3)) > 1 ||
				std::abs(int(v555 & 31) - int(x[0] >> 3)) > 1;
			top += (v555 & 0x8000) != 0;
		}
		check(bad == 0 && bgrDiffer == 0 && alpha == 0 && top == 0, fmt("the four formats agree (%ld R8G8B8 pixels not X8R8G8B8's, %ld differing "
			"16-bit values, %ld alpha not 255, %ld X1 bits set)", bgrDiffer, bad, alpha, top));
		// An offset and a smaller destination: only that rectangle is written.
		std::vector<uint8_t> box(size_t(64) * 48 * 4, 0xAB);
		check(p->render(box.data(), 64 * 4, rtsmovie::PixelFormat::X8R8G8B8, 10, 8, 64 - 10, 48 - 8),
			"converted at (10, 8) into a 64 x 48 buffer");
		long outside = 0, insideOk = 0;
		for (int y = 0; y < 48; ++y)
			for (int x = 0; x < 64; ++x)
			{
				const uint8_t *px = &box[(size_t(y) * 64 + x) * 4];
				const bool in = x >= 10 && y >= 8;
				if (!in)
					outside += px[0] != 0xAB || px[3] != 0xAB;
				else
					insideOk += std::memcmp(px, &bgra[(size_t(y - 8) * w + (x - 10)) * 4], 4) == 0;
			}
		check(outside == 0 && insideOk == 54 * 40, fmt("... the frame's top-left part there, nothing else touched (%ld outside, %ld of %d inside)",
			outside, insideOk, 54 * 40));
		// R8G8B8 the same way (its rows packed from the 32-bit conversion).
		std::vector<uint8_t> box24(size_t(64) * 48 * 3, 0xAB);
		check(p->render(box24.data(), 64 * 3, rtsmovie::PixelFormat::R8G8B8, 10, 8, 64 - 10, 48 - 8),
			"R8G8B8 converted at (10, 8) into a 64 x 48 buffer");
		outside = 0, insideOk = 0;
		for (int y = 0; y < 48; ++y)
			for (int x = 0; x < 64; ++x)
			{
				const uint8_t *px = &box24[(size_t(y) * 64 + x) * 3];
				if (!(x >= 10 && y >= 8))
					outside += px[0] != 0xAB || px[1] != 0xAB || px[2] != 0xAB;
				else
					insideOk += std::memcmp(px, &bgra[(size_t(y - 8) * w + (x - 10)) * 4], 3) == 0;
			}
		check(outside == 0 && insideOk == 54 * 40, fmt("... the frame's top-left part there, nothing else touched (%ld outside, %ld of %d inside)",
			outside, insideOk, 54 * 40));
		check(!p->render(box24.data(), 64 * 3 - 1, rtsmovie::PixelFormat::R8G8B8, 0, 0, 64, 48), "an R8G8B8 pitch too small for the row is refused");
		check(!p->render(box.data(), 10, rtsmovie::PixelFormat::X8R8G8B8, 0, 0, 64, 48), "a pitch too small for the row is refused");
		check(!p->render(nullptr, w * 4, rtsmovie::PixelFormat::X8R8G8B8, 0, 0, w, h), "no buffer: refused");
	}
	// (batch 42b) frameGoto's numbering: BinkGoto's, from 1 (BinkVideoPlayer.cpp
	// passes the engine's number on; its frameIndex() is FrameNum - 1).
	{
		clock.t = 0;
		std::unique_ptr<rtsmovie::Playback> p = started(movie, clock);
		const int n = info.frameCount;
		const int cases[][2] = { { 1, 0 }, { 2, 1 }, { 60, 59 }, { 0, 0 }, { -5, 0 }, { INT_MIN, 0 }, { n - 1, n - 2 }, { n, n - 1 }, { n + 1, n - 1 },
			{ INT_MAX, n - 1 } };
		std::string got;
		bool all = true;
		for (const auto &c : cases)
		{
			p->frameGoto(c[0]);
			all = all && p->frameIndex() == c[1];
			got += fmt(" %d->%d", c[0], p->frameIndex());
		}
		check(all, "frameGoto(n) is index n - 1 (0 and below: 0; frameCount() and past: the last):" + got);
		p->frameGoto(2);
		const bool ready = readyNow(*p);
		p->frameDecompress();
		int index = -1, luma = 0;
		uint32_t a = 0;
		p->currentDigest(index, a, luma);
		check(ready && index == 1 && a == digests[1], fmt("... frameGoto(2) shows index 1 as decoded in order (frame %d)", index));
	}
	// (batch 42b) Stepping::Exact: a late frame moves one frame, the late
	// ones due at once; the pictures more than kMaxLagMicros behind the
	// sound hold it (the channel paused) until they reach it.
	{
		clock.t = 0;
		std::unique_ptr<rtsmovie::Playback> p = rtsmovie::Playback::open(std::vector<uint8_t>(movie), &why);
		std::shared_ptr<CaptureChannel> sink = std::make_shared<CaptureChannel>(info.audioRate, info.audioChannels);
		sink->live = true;
		p->setClock(&clock);
		p->attachAudio(sink);
		p->setStepping(rtsmovie::Stepping::Exact);
		p->start(&why);
		readyNow(*p);
		p->frameDecompress();
		p->frameNext();
		p->waitDecoded(1, 2000);
		auto hear = [&](int k, int extra) {
			std::lock_guard<std::mutex> l(sink->lock);
			sink->heard = int64_t(k) * info.audioRate * info.fpsDen / info.fpsNum + extra;
		};
		hear(1, 1);
		readyNow(*p);
		p->frameDecompress();
		hear(40, 10);	// the sound at frame 40, the picture at 1
		p->frameNext();
		const rtsmovie::Stats s = p->stats();
		bool paused;
		{
			std::lock_guard<std::mutex> l(sink->lock);
			paused = sink->paused;
		}
		check(p->frameIndex() == 2 && s.skipped == 0 && s.holds == 1 && paused,
			fmt("Exact: a late frame moves one frame (index %d, %d skipped) and the sound, %.2f s ahead, is held (holds %d, paused %d)",
				p->frameIndex(), s.skipped, s.worstLag / 1e6, s.holds, int(paused)));
		// Frames 2..40 due at once, each as decoded in order; at 41 the sound goes on.
		bool inOrder = true, atOnce = true;
		for (int k = 2; k <= 40; ++k)
		{
			atOnce = atOnce && readyNow(*p);
			p->frameDecompress();
			int index = -1, luma = 0;
			uint32_t a = 0;
			p->currentDigest(index, a, luma);
			inOrder = inOrder && index == k && a == digests[size_t(k)];
			p->frameNext();
		}
		{
			std::lock_guard<std::mutex> l(sink->lock);
			paused = sink->paused;
		}
		const bool waits = !p->isFrameReady();
		hear(41, 1);
		const bool due = readyNow(*p);
		check(atOnce && inOrder && p->frameIndex() == 41 && !paused && waits && due && p->stats().holds == 1,
			fmt("... frames 2 to 40 due at once and as decoded, at 41 the sound plays again (paused %d) and frame 41 waits for it (waits %d, "
				"then due %d)", int(paused), int(waits), int(due)));
	}
	// ... and without sound: the wall clock is held the same way.
	{
		clock.t = 0;
		std::unique_ptr<rtsmovie::Playback> p = started(movie, clock);
		p->setStepping(rtsmovie::Stepping::Exact);
		readyNow(*p);
		p->frameDecompress();
		clock.t = 2000000;	// a 2 s stall of the caller on frame 0
		p->frameNext();
		const int heldAt = p->stats().holds;
		int shown = 0;
		while (p->frameIndex() < info.frameCount - 1 && p->waitDecoded(p->frameIndex(), 2000) && p->isFrameReady())
		{
			p->frameDecompress();
			p->frameNext();
			++shown;
			if (shown > info.frameCount)
				break;
		}
		const int reached = p->frameIndex();
		clock.t += frameTime(info, reached) - 2000000 + 1;
		const bool due = readyNow(*p);
		check(heldAt == 1 && reached == frameTimeIndex(info, 2000000) + 1 && due,
			fmt("Exact on the wall clock: a 2 s stall holds the clock (holds %d); the frames up to 2 s due at once (to index %d), then by "
				"the clock again from 2 s (%d)", heldAt, reached, int(due)));
	}
	// (batch 42b) After the wrap the sound waits for the engine's next
	// frame (a window paused on its last frame: WINDOW_PLAY_MOVIE_SHOW_LAST_FRAME).
	{
		clock.t = 0;
		std::unique_ptr<rtsmovie::Playback> p = rtsmovie::Playback::open(std::vector<uint8_t>(movie), &why);
		std::shared_ptr<CaptureChannel> sink = std::make_shared<CaptureChannel>(info.audioRate, info.audioChannels);
		p->setClock(&clock);
		p->attachAudio(sink);
		p->start(&why);
		for (int k = 0; k < info.frameCount; ++k)
		{
			clock.t = frameTime(info, k);
			readyNow(*p);
			p->frameDecompress();
			p->frameNext();
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(300));	// the decoder decodes the opening again
		bool pausedAfterWrap, pausedAfterAsk;
		size_t queuedAfterWrap;
		{
			std::lock_guard<std::mutex> l(sink->lock);
			pausedAfterWrap = sink->paused;
			queuedAfterWrap = sink->pcm.size() / size_t(sink->c);
		}
		p->isFrameReady();
		{
			std::lock_guard<std::mutex> l(sink->lock);
			pausedAfterAsk = sink->paused;
		}
		check(p->frameIndex() == 0 && pausedAfterWrap && queuedAfterWrap > 0 && !pausedAfterAsk,
			fmt("the wrap: the channel paused with the opening's sound queued (%zu frames) until the engine asks for a frame (paused %d, then %d)",
				queuedAfterWrap, int(pausedAfterWrap), int(pausedAfterAsk)));
	}
	// (batch 42b) The signature: what FFmpeg's bink demuxer takes (its
	// probe), Bink 1's revisions; Bink 2 ("KB2"), which it takes too, has no
	// decoder and is refused.
	{
		std::string ours, theirs, mismatch;
		std::vector<uint8_t> head(movie.begin(), movie.begin() + 4096);
		head.resize(4096 + AVPROBE_PADDING_SIZE, 0);
		for (int c = 1; c < 256; ++c)
		{
			std::vector<uint8_t> b = movie;
			b[3] = uint8_t(c);
			why.clear();
			std::unique_ptr<rtsmovie::Playback> q = rtsmovie::Playback::open(std::move(b), &why);
			const bool accepted = q || why != "not a Bink 1 file (its signature)";
			head[3] = uint8_t(c);
			AVProbeData pd = {};
			pd.filename = "";
			pd.buf = head.data();
			pd.buf_size = 4096;
			int score = 0;
			const AVInputFormat *f = av_probe_input_format3(&pd, 1, &score);
			const bool demuxer = f && std::strcmp(f->name, "bink") == 0;
			if (accepted)
				ours += char(c);
			if (demuxer)
				theirs += char(c);
			if (accepted != demuxer)
				mismatch += fmt(" %d", c);
		}
		check(mismatch.empty() && ours == "bfghik", "the signature check takes the Bink 1 revisions the demuxer's probe takes (ours \"" + ours +
			"\", the probe's \"" + theirs + "\"" + (mismatch.empty() ? "" : ", differing:" + mismatch) + ")");
		std::vector<uint8_t> b2 = movie;
		std::memcpy(b2.data(), "KB2a", 4);
		std::memcpy(head.data(), "KB2a", 4);
		AVProbeData pd = {};
		pd.filename = "";
		pd.buf = head.data();
		pd.buf_size = 4096;
		int score = 0;
		const AVInputFormat *f = av_probe_input_format3(&pd, 1, &score);
		std::unique_ptr<rtsmovie::Playback> q = rtsmovie::Playback::open(std::move(b2), &why);
		check(!q && f && std::strcmp(f->name, "bink") == 0, "a Bink 2 header (KB2a) is refused (" + why + "; the demuxer would take it: no decoder)");
	}
	// (batch 42b) Revision 'k' (no retail file has it: all are 'i'): the
	// logo's header made a 'k' header (its extra field after the sound track
	// count, bink.c's "unknown new field", the file size and the frame index
	// moved by it). It opens; its sound decodes as the 'i' file's, sample for
	// sample; its pictures are 'i' bitstreams that FFmpeg reads as 'k' (a
	// bit more per plane): decode errors, which the loops play through.
	{
		uint32_t frames = 0, tracks = 0, size = 0;
		std::memcpy(&size, &movie[4], 4);
		std::memcpy(&frames, &movie[8], 4);
		std::memcpy(&tracks, &movie[40], 4);
		const size_t index = 44 + size_t(tracks) * 12;
		std::vector<uint8_t> k(movie.begin(), movie.begin() + 44);
		k.insert(k.end(), 4, 0);
		k.insert(k.end(), movie.begin() + 44, movie.begin() + std::ptrdiff_t(index));
		k[3] = 'k';
		size += 4;
		std::memcpy(&k[4], &size, 4);
		for (uint32_t i = 0; i <= frames; ++i)
		{
			uint32_t at = 0;
			std::memcpy(&at, &movie[index + size_t(i) * 4], 4);
			at += 4;
			const uint8_t *bytes = reinterpret_cast<const uint8_t *>(&at);
			k.insert(k.end(), bytes, bytes + 4);
		}
		k.insert(k.end(), movie.begin() + std::ptrdiff_t(index + size_t(frames + 1) * 4), movie.end());
		clock.t = 0;
		std::unique_ptr<rtsmovie::Playback> p = rtsmovie::Playback::open(std::vector<uint8_t>(k), &why);
		check(p != nullptr && p->info().frameCount == info.frameCount && p->info().hasAudio && p->info().audioRate == info.audioRate,
			"a 'BIKk' header opens (" + (p ? fmt("%d frames, sound %d Hz", p->info().frameCount, p->info().audioRate) : why) + ")");
		if (p)
		{
			std::shared_ptr<CaptureChannel> sink = std::make_shared<CaptureChannel>(info.audioRate, info.audioChannels);
			p->setClock(&clock);
			p->attachAudio(sink);
			p->start(&why);
			const bool stopped = displayLoop(*p, clock, info.frameCount * 3);
			p->waitDecoded(info.frameCount, 5000);
			const rtsmovie::Stats st = p->stats();
			bool same;
			{
				std::lock_guard<std::mutex> l(sink->lock);
				same = sink->pcm == refPcm;
			}
			check(stopped && same && st.decodeErrors > 0, fmt("... plays to its end in Display's loop, its sound the 'i' file's sample for sample "
				"(%d), its pictures misread (%d decode errors, %d frames decoded)", int(same), st.decodeErrors, st.decoded));
			clock.t = 0;
			std::unique_ptr<rtsmovie::Playback> q = started(k, clock);
			check(q && blockingLoop(*q, clock, 200000), "... and ends the loading screens' loop");
		}
	}
	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	return s_failures == 0 ? 0 : 1;
}

//-------------------------------------------------------------------------------------------------
// inject

int runInject(const std::string &file)
{
	std::vector<uint8_t> movie;
	if (!readFile(file, movie))
	{
		std::printf("SKIP: no movie at '%s' (the retail install)\n", file.c_str());
		return 77;
	}
	ManualClock clock;
	std::string why;
	// The open's FFmpeg allocations, each failed in turn.
	int refusedOpen = 0, silent = 0;
	long points = 0;
	for (long n = 1; n < 100; ++n)
	{
		rtsmovie::test::resetAllocations();
		rtsmovie::test::failAllocation(0, n);
		std::unique_ptr<rtsmovie::Playback> p = rtsmovie::Playback::open(std::vector<uint8_t>(movie), &why);
		const long calls = rtsmovie::test::allocations(0);
		rtsmovie::test::resetAllocations();
		if (calls < n)
		{
			check(p && p->info().hasAudio, "with no failure left the movie opens with its sound");
			break;
		}
		++points;
		if (!p)
		{
			++refusedOpen;
			check(!why.empty(), fmt("open with FFmpeg allocation %ld failing: refused (%s)", n, why.c_str()));
			continue;
		}
		// The sound's allocations failing: the movie plays silent.
		if (!p->info().hasAudio)
			++silent;
		p->setClock(&clock);
		clock.t = 0;
		check(p->start(&why) && displayLoop(*p, clock, p->frameCount() * 3), fmt("open with FFmpeg allocation %ld failing: plays %s", n,
			p->info().hasAudio ? "with its sound" : "without its sound"));
	}
	std::printf("inject: %ld FFmpeg allocations of the open failed in turn: %d refused, %d silent\n", points, refusedOpen, silent);
	check(points >= 10 && refusedOpen > 0 && silent > 0, "every one failed once (the format, I/O, codecs, frames, the resampler)");
	// The conversion's.
	{
		clock.t = 0;
		std::unique_ptr<rtsmovie::Playback> p = started(movie, clock);
		readyNow(*p);
		p->frameDecompress();
		std::vector<uint8_t> out(size_t(p->info().width) * p->info().height * 4);
		rtsmovie::test::failAllocation(2, 1);
		const bool failed = !p->render(out.data(), p->info().width * 4, rtsmovie::PixelFormat::X8R8G8B8, 0, 0, p->info().width, p->info().height);
		rtsmovie::test::resetAllocations();
		const bool after = p->render(out.data(), p->info().width * 4, rtsmovie::PixelFormat::X8R8G8B8, 0, 0, p->info().width, p->info().height);
		check(failed && after, "a conversion whose scaler cannot be made fails, the next one works");
	}
	// Each C++ allocation of open, start, five frames and the close.
	alloc_inject::Outcome o = alloc_inject::injectEach([&](alloc_inject::Injector &inj) -> std::string {
		std::vector<uint8_t> bytes = movie;
		ManualClock c;
		std::string w;
		std::unique_ptr<rtsmovie::Playback> p = inj.call([&] { return rtsmovie::Playback::open(std::move(bytes), &w); },
			std::unique_ptr<rtsmovie::Playback>());
		if (!p)
			return w.empty() ? "refused without a reason" : "";
		p->setClock(&c);
		const bool started = inj.call([&] { return p->start(&w); }, false);
		if (!started)
		{
			inj.call([&] { p.reset(); return true; }, false);
			return w.empty() ? "a start refused without a reason" : "";
		}
		for (int k = 0; k < 5; ++k)
		{
			c.t = frameTime(p->info(), k);
			inj.call([&] { readyNow(*p); p->frameDecompress(); p->frameNext(); return true; }, false);
		}
		inj.call([&] { p.reset(); return true; }, false);
		return "";
	});
	std::printf("inject: %zu C++ allocation(s) failed in turn, %zu run(s) broke (first %zu: %s)\n", o.points, o.failedRuns, o.first, o.why.c_str());
	check(o.points >= 3 && o.failedRuns == 0, "each C++ allocation of open, start, frames and close failed once: refused or played, nothing escaped or left");
	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	return s_failures == 0 ? 0 : 1;
}

//-------------------------------------------------------------------------------------------------
// threads

int runThreads(const std::string &file)
{
	std::vector<uint8_t> movie;
	if (!readFile(file, movie))
	{
		std::printf("SKIP: no movie at '%s' (the retail install)\n", file.c_str());
		return 77;
	}
	std::string why;
	int rounds = 0, wraps = 0, gotos = 0;
	for (int round = 0; round < 12; ++round)
	{
		std::unique_ptr<rtsmovie::Playback> p = rtsmovie::Playback::open(std::vector<uint8_t>(movie), &why);
		const rtsmovie::Info info = p->info();
		std::shared_ptr<CaptureChannel> sink = std::make_shared<CaptureChannel>(info.audioRate, info.audioChannels);
		sink->live = true;
		sink->capacity = size_t(info.audioRate);	// a second: the FIFO refuses beyond it
		p->attachAudio(sink);
		std::atomic<bool> stop{ false };
		// The sound output: drains in real time (8x, to keep the test short).
		std::thread output([&] {
			const auto start = std::chrono::steady_clock::now();
			while (!stop)
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(2));
				const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
				std::lock_guard<std::mutex> l(sink->lock);
				sink->heard = std::min<int64_t>(int64_t(sink->pcm.size() / size_t(sink->c)), int64_t(s * 8 * info.audioRate));
			}
		});
		p->start(&why);
		const auto start = std::chrono::steady_clock::now();
		std::vector<uint8_t> buffer(size_t(info.width) * info.height * 4);
		const int stopAfter = 20 + round * 7;
		for (int pass = 0; pass < stopAfter; ++pass)
		{
			if (p->isFrameReady())
			{
				p->frameDecompress();
				p->render(buffer.data(), info.width * 4, rtsmovie::PixelFormat::X8R8G8B8, 0, 0, info.width, info.height);
				if (p->frameIndex() == p->frameCount() - 1)
					++wraps;
				p->frameNext();
			}
			if (pass % 9 == 4)
			{
				p->frameGoto(pass * 3 % info.frameCount);
				++gotos;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
			p->stats();
			p->setGain(0.5f);
		}
		// Closed mid-play (the decoder thread busy or waiting).
		p.reset();
		stop = true;
		output.join();
		++rounds;
		(void)start;
	}
	check(rounds == 12 && gotos > 0, fmt("12 rounds of playing, restarting (%d gotos, %d wraps) and closing mid-play against a draining output", gotos, wraps));
	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	return s_failures == 0 ? 0 : 1;
}

//-------------------------------------------------------------------------------------------------
// restarts (batch 42b)

/// Every frame's digest in order, and the whole sound (a step clock, every frame taken).
void reference(const std::vector<uint8_t> &movie, std::vector<uint32_t> &digests, std::vector<int16_t> &pcm, rtsmovie::Info &info)
{
	ManualClock clock;
	std::string why;
	std::unique_ptr<rtsmovie::Playback> ref = rtsmovie::Playback::open(std::vector<uint8_t>(movie), &why);
	info = ref->info();
	std::shared_ptr<CaptureChannel> sink = std::make_shared<CaptureChannel>(info.audioRate, std::max(1, info.audioChannels));
	ref->setClock(&clock);
	ref->attachAudio(sink);
	ref->start(&why);
	for (int k = 0; k < info.frameCount; ++k)
	{
		clock.t = frameTime(info, k);
		readyNow(*ref);
		ref->frameDecompress();
		int index = 0, luma = 0;
		uint32_t a = 0;
		ref->currentDigest(index, a, luma);
		digests.push_back(a);
		if (k + 1 < info.frameCount)
			ref->frameNext();
	}
	ref->waitDecoded(info.frameCount, 10000);
	std::lock_guard<std::mutex> l(sink->lock);
	pcm = sink->pcm;
}

int runRestarts(const std::string &file)
{
	std::vector<uint8_t> movie;
	if (!readFile(file, movie))
	{
		std::printf("SKIP: no movie at '%s' (the retail install)\n", file.c_str());
		return 77;
	}
	std::vector<uint32_t> digests;
	std::vector<int16_t> refPcm;
	rtsmovie::Info info;
	reference(movie, digests, refPcm, info);
	check(info.hasAudio && int(digests.size()) == info.frameCount, fmt("the fixture: %d frames with sound", info.frameCount));
	std::mt19937 rng(4242);
	std::string why;
	// frameGoto(1) at random moments while the decoder decodes (it decodes
	// whenever a frame is taken and leaves room): the next frame shown is
	// frame 0, then frame 1, as decoded in order. (Batch 42's mutant m13, the
	// push's generation check removed, queued a picture of the generation
	// before the restart after it.)
	{
		ManualClock clock;
		std::unique_ptr<rtsmovie::Playback> p = started(movie, clock);
		int wrong = 0, notReady = 0;
		int64_t base = 0;
		for (int round = 0; round < 300; ++round)
		{
			const int ahead = 1 + int(rng() % 30);
			for (int k = 1; k <= ahead && p->frameIndex() < info.frameCount - 1; ++k)
			{
				p->frameNext();
				clock.t = base + frameTime(info, p->frameIndex());
				readyNow(*p);
				p->frameDecompress();	// (room: the decoder decodes the next packet)
			}
			const int wait = int(rng() % 2500);
			if (wait > 0)
				std::this_thread::sleep_for(std::chrono::microseconds(wait));
			p->frameGoto(1);
			base = clock.t;
			for (int k = 0; k < 2; ++k)
			{
				if (k == 1)
				{
					p->frameNext();
					clock.t = base + frameTime(info, 1);
				}
				const bool ready = readyNow(*p);
				p->frameDecompress();
				int index = -1, luma = 0;
				uint32_t a = 0;
				const bool have = p->currentDigest(index, a, luma);
				notReady += !ready;
				if (!have || index != k || a != digests[size_t(k)])
				{
					if (wrong < 5)
						std::printf("restart %d: frame %d shown as index %d (%s)\n", round, k, have ? index : -1, have && index == k ? "other pixels" : "");
					++wrong;
				}
			}
		}
		check(wrong == 0 && notReady == 0, fmt("300 frameGoto(1) at random moments of the decoding: frames 0 and 1 as decoded in order every time "
			"(%d wrong, %d not ready)", wrong, notReady));
	}
	// 300 restarts against a channel whose flush takes 2 ms: the decoder
	// cannot queue the new generation's sound before the flush (batch 42's
	// restart flushed after its lock: the decoder's first sound of the new
	// generation, its first 0.76 s packet, was refused, and the sound
	// started later in the track than the picture).
	{
		ManualClock clock;
		std::unique_ptr<rtsmovie::Playback> p = rtsmovie::Playback::open(std::vector<uint8_t>(movie), &why);
		std::shared_ptr<CaptureChannel> sink = std::make_shared<CaptureChannel>(info.audioRate, info.audioChannels);
		sink->flushDelayMicros = 2000;
		p->setClock(&clock);
		p->attachAudio(sink);
		p->start(&why);
		int lost = 0, wrongStart = 0, waited = 0;
		for (int round = 0; round < 300; ++round)
		{
			if (round % 3 == 2)
				std::this_thread::sleep_for(std::chrono::microseconds(rng() % 3000));	// (some with the decoder idle, some mid-decode)
			p->frameGoto(1);
			// The new generation's first sound in the channel (the decoder
			// counts it, then queues it: both waited for).
			bool some = false;
			for (int w = 0; w < 2000 && !some; ++w)
			{
				some = p->stats().audioFrames > 0 && sink->frames() > 0;
				if (!some)
					std::this_thread::sleep_for(std::chrono::microseconds(200));
			}
			waited += !some;
			const rtsmovie::Stats st = p->stats();
			std::lock_guard<std::mutex> l(sink->lock);
			const size_t n = std::min(sink->pcm.size(), refPcm.size());
			lost += st.audioDropped > 0;	// (the decoder's count of its sound the channel refused, this generation's)
			wrongStart += n == 0 || !std::equal(sink->pcm.begin(), sink->pcm.begin() + std::ptrdiff_t(n), refPcm.begin());
		}
		check(lost == 0 && wrongStart == 0 && waited == 0, fmt("300 restarts against a slow flush: none of the new generation's sound refused, "
			"each from the sound's start (%d lost, %d starting elsewhere, %d without sound)", lost, wrongStart, waited));
	}
	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	return s_failures == 0 ? 0 : 1;
}

//-------------------------------------------------------------------------------------------------
// loadscreens (batch 42b)

/// A sound output that plays by the test clock: what was queued is heard at
/// the sample rate while not paused (the consumer's thread reads the clock).
struct ClockChannel : rtsmovie::AudioChannel
{
	std::mutex lock;
	ManualClock *clock;
	uint32_t gen = 0;
	int64_t queued = 0, playedMicros = 0, last = 0;
	bool paused = false;
	int r, c;
	ClockChannel(ManualClock *clock_, int rate_, int channels_) : clock(clock_), r(rate_), c(channels_) { last = clock->t; }
	void advance()
	{
		const int64_t now = clock->t;
		if (!paused)
			playedMicros = std::min(playedMicros + (now - last), queued * 1000000 / r);
		last = now;
	}
	int64_t heard() const { return std::min(queued, playedMicros * r / 1000000); }
	virtual int queue(uint32_t g, const int16_t *, int frames) override
	{
		std::lock_guard<std::mutex> l(lock);
		if (g != gen)
			return 0;
		queued += frames;
		return frames;
	}
	virtual void flush(uint32_t g) override
	{
		std::lock_guard<std::mutex> l(lock);
		advance();
		gen = g;
		queued = playedMicros = 0;
	}
	virtual bool played(int64_t &frames) override
	{
		std::lock_guard<std::mutex> l(lock);
		advance();
		frames = heard();
		return true;
	}
	virtual int64_t pending() override
	{
		std::lock_guard<std::mutex> l(lock);
		return queued - heard();
	}
	virtual void setGain(float) override {}
	virtual void setPaused(bool p) override
	{
		std::lock_guard<std::mutex> l(lock);
		advance();
		paused = p;
	}
	virtual int rate() const override { return r; }
	virtual int channels() const override { return c; }
	double seconds()
	{
		std::lock_guard<std::mutex> l(lock);
		advance();
		return double(heard()) / r;
	}
};

struct LoopRun
{
	std::vector<int> seen;		///< frame numbers the engine's code was given, in order
	double worstLag = 0;		///< the sound ahead of the picture shown, at its worst (s)
	double worstLagAfter = 0;	///< ... from 100 passes after the stall on
	double endLag = 0;			///< ... at the loop's end
	double length = 0;			///< the loop's time (s)
	int holds = 0, skipped = 0;
	bool ended = false;
};

/// LoadScreen.cpp's loop over MOVIE: GENERALS (SinglePlayerLoadScreen:
/// moveWindows(frameIndex()) before frameNext) or not (ChallengeLoadScreen:
/// activatePieces(frameIndex()) after it); PASS microseconds of work each
/// pass that shows a frame (Sleep(1) when none is ready), STALLAT the frame
/// whose pass takes 3 s more (-1: none).
LoopRun loadLoop(const std::vector<uint8_t> &movie, bool generals, rtsmovie::Stepping stepping, int64_t pass, int stallAt)
{
	LoopRun out;
	ManualClock clock;
	std::string why;
	std::unique_ptr<rtsmovie::Playback> p = rtsmovie::Playback::open(std::vector<uint8_t>(movie), &why);
	const rtsmovie::Info info = p->info();
	std::shared_ptr<ClockChannel> sound = std::make_shared<ClockChannel>(&clock, info.audioRate, info.audioChannels);
	p->setClock(&clock);
	p->attachAudio(sound);
	p->setStepping(stepping);
	p->start(&why);
	int passes = 0, stallPass = -1;
	while (p->frameIndex() < p->frameCount() - 1 && passes < 200000)
	{
		if (!p->isFrameReady())
		{
			if (!p->waitDecoded(p->frameIndex(), 0))
			{
				p->waitDecoded(p->frameIndex(), 20);	// (the decoder, in real time: not the loop's time)
				continue;
			}
			clock.t += 1000;	// Sleep(1)
			continue;
		}
		p->frameDecompress();
		const int shown = p->frameIndex();
		if (generals)
			out.seen.push_back(shown);
		p->frameNext();
		if (!generals)
			out.seen.push_back(p->frameIndex());
		const double lag = sound->seconds() - double(shown) * info.fpsDen / info.fpsNum;
		out.worstLag = std::max(out.worstLag, lag);
		if (stallPass >= 0 && passes >= stallPass + 100)
			out.worstLagAfter = std::max(out.worstLagAfter, lag);
		clock.t += pass;
		if (shown == stallAt)
		{
			clock.t += 3000000;
			stallPass = passes;
		}
		++passes;
	}
	out.ended = p->frameIndex() == p->frameCount() - 1;
	out.endLag = sound->seconds() - double(p->frameIndex()) * info.fpsDen / info.fpsNum;
	out.length = clock.t / 1e6;
	out.holds = p->stats().holds;
	out.skipped = p->stats().skipped;
	return out;
}

int runLoadScreens(const std::string &generalsFile, const std::string &zhFile)
{
	std::vector<uint8_t> generals, zh;
	if (!readFile(generalsFile, generals) || !readFile(zhFile, zh))
	{
		std::printf("SKIP: no movie at '%s' or '%s' (the retail installs)\n", generalsFile.c_str(), zhFile.c_str());
		return 77;
	}
	// The frame numbers the loading screens act on (Core/GameEngine/Source/
	// GameClient/GUI/LoadScreen.cpp): SinglePlayerLoadScreen::moveWindows
	// (Generals' campaign: STATE_SHOW_LOCATION 251, STATE_BEGIN_BRIEFING 255
	// the briefing voice, STATE_BEGIN_ANIMATING_TEXT 356 the objectives, the
	// cameos shown and hidden at 434 / 459, 464 / 492, 497 / 524, and one
	// objective character a frame from 357 to STATE_END_ANIMATING_TEXT 730);
	// ChallengeLoadScreen::activatePieces (Zero Hour's Generals Challenge, the
	// enum at the top of the file: FRAME_TITLES_START 20, FRAME_TELETYPE_START
	// 24, FRAME_PORTRAITS_START 35 the portrait movies, the circles 50, 52,
	// 63, 74, 75, 80, 81, FRAME_VS_ANIM_START 98 the VS movie and the
	// announcer, FRAME_RIGHT_VOICE 140 the opponent's voice).
	std::vector<int> generalsTriggers = { 251, 255, 356, 434, 459, 464, 492, 497, 524 };
	for (int f = 357; f <= 730; ++f)
		generalsTriggers.push_back(f);
	const std::vector<int> challengeTriggers = { 20, 24, 35, 50, 52, 63, 74, 75, 80, 81, 98, 140 };
	struct Movie
	{
		const char *name;
		const std::vector<uint8_t> *bytes;
		bool generals;
		const std::vector<int> *triggers;
		int stallAt;
	};
	const Movie movies[] = { { "USA01_Final_00s.bik (Generals' campaign)", &generals, true, &generalsTriggers, 300 },
		{ "GC_Background.bik (the Generals Challenge)", &zh, false, &challengeTriggers, 60 } };
	const double bound = rtsmovie::kMaxLagMicros / 1e6;
	for (const Movie &m : movies)
	{
		std::string why;
		std::unique_ptr<rtsmovie::Playback> probe = rtsmovie::Playback::open(std::vector<uint8_t>(*m.bytes), &why);
		if (!probe || !probe->info().hasAudio)
		{
			check(false, fmt("%s opens with sound (%s)", m.name, why.c_str()));
			continue;
		}
		const rtsmovie::Info info = probe->info();
		probe.reset();
		const double length = double(info.frameCount - 1) * info.fpsDen / info.fpsNum;
		std::printf("%s: %d frames at %d/%d\n", m.name, info.frameCount, info.fpsNum, info.fpsDen);
		for (const int64_t pass : { int64_t(16667), int64_t(33000), int64_t(40000), int64_t(50000), int64_t(-16667) })
		{
			const bool stall = pass < 0;
			const int64_t us = stall ? -pass : pass;
			const LoopRun r = loadLoop(*m.bytes, m.generals, rtsmovie::Stepping::Exact, us, stall ? m.stallAt : -1);
			// Every frame number of the loop, in order, once.
			const int first = m.generals ? 0 : 1, last = m.generals ? info.frameCount - 2 : info.frameCount - 1;
			bool every = int(r.seen.size()) == last - first + 1;
			for (size_t i = 0; every && i < r.seen.size(); ++i)
				every = r.seen[i] == first + int(i);
			std::string missing;
			for (int t : *m.triggers)
				if (std::find(r.seen.begin(), r.seen.end(), t) == r.seen.end())
					missing += fmt(" %d", t);
			const double passS = us / 1e6, frameS = double(info.fpsDen) / info.fpsNum;
			const double allowed = bound + passS + frameS + 0.002;
			const bool inStep = stall ? r.worstLagAfter <= allowed : r.worstLag <= allowed;
			check(r.ended && every && missing.empty() && r.skipped == 0 && inStep && std::fabs(r.endLag) <= allowed,
				fmt("%s, Exact, %.1f ms passes%s: frames %d to %d each once in order (%zu given), every trigger seen%s%s; the sound at most %.3f s "
					"ahead%s (%.3f s; at the end %.3f s), %d hold(s), %.2f s for a %.2f s movie", m.name, us / 1000.0, stall ? " and a 3 s stall" : "",
					first, last, r.seen.size(), missing.empty() ? "" : " (missing:", missing.empty() ? "" : (missing + ")").c_str(), allowed,
					stall ? " from 100 passes after the stall" : "", stall ? r.worstLagAfter : r.worstLag, r.endLag, r.holds, r.length, length));
			if (!stall && us <= 33000)
				check(r.holds == 0 && r.length < length + 0.2, fmt("... at %.1f ms (under a frame) the sound is never held and the movie keeps its length",
					us / 1000.0));
			if (!stall && us >= 40000)
				check(r.holds > 0 && r.length > length + 0.5, fmt("... at %.1f ms (over a frame) the sound is held %d time(s): the movie takes %.2f s",
					us / 1000.0, r.holds, r.length));
			if (stall)
				check(r.worstLag > allowed && r.holds > 0, fmt("... the stall put the sound %.2f s ahead, held until the pictures caught up", r.worstLag));
		}
		// The probe's own check: by the clock at 50 ms the loop skips frame numbers.
		const LoopRun c = loadLoop(*m.bytes, m.generals, rtsmovie::Stepping::Clock, 50000, -1);
		int missed = 0;
		for (int t : *m.triggers)
			missed += std::find(c.seen.begin(), c.seen.end(), t) == c.seen.end();
		check(c.ended && c.skipped > 0 && missed > 0, fmt("%s, Clock, 50 ms passes: %d frames skipped, %d of %zu trigger frames never given (why the "
			"loading screens step Exact)", m.name, c.skipped, missed, m.triggers->size()));
	}
	std::printf("%s (%d failure(s))\n", s_failures == 0 ? "PASS" : "FAIL", s_failures);
	return s_failures == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char **argv)
{
	// (Unbuffered: LeakSanitizer ends the process without flushing stdio.)
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	if (argc >= 4 && std::strcmp(argv[1], "retail") == 0)
		return runRetail(argv[2], argv[3]);
	// A path relative to an install: "zh:Data/English/Movies/EA_LOGO.BIK".
	auto resolve = [](std::string file) {
		if (file.compare(0, 3, "zh:") == 0)
			return installOf("zh") + "/" + file.substr(3);
		if (file.compare(0, 9, "generals:") == 0)
			return installOf("generals") + "/" + file.substr(9);
		return file;
	};
	if (argc >= 4 && std::strcmp(argv[1], "loadscreens") == 0)
		return runLoadScreens(resolve(argv[2]), resolve(argv[3]));
	if (argc >= 3)
	{
		const std::string file = resolve(argv[2]);
		if (std::strcmp(argv[1], "restarts") == 0)
			return runRestarts(file);
		if (std::strcmp(argv[1], "faults") == 0)
			return runFaults(file);
		if (std::strcmp(argv[1], "inject") == 0)
			return runInject(file);
		if (std::strcmp(argv[1], "threads") == 0)
			return runThreads(file);
	}
	std::printf("usage: native_movie_playback_test retail GAME TABLE | faults FILE | inject FILE | threads FILE | restarts FILE | "
		"loadscreens GENERALS_FILE ZH_FILE\n");
	return 2;
}
