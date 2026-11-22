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
//       (Data/retail_movies_<game>.tsv, tools/movie_reference.py: ffprobe's
//       and ffmpeg's own decode): the header (size, rate, frame count, sound
//       tracks), every frame decoded in order through the decoder thread to
//       the last one (the clock a test clock at each frame's time), the
//       adler32 of the first, middle and last frame's planes and their
//       brightest luma as ffmpeg's, the sound's sample frames and adler32 as
//       ffmpeg's s16 output, its length against the pictures', the wrap to
//       frame 0 after the last (frame 0 again), the last frame converted.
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
// Exit 77 without the install or the file (a message says which).

#include "NativeVideoDevice/MoviePlayback.h"

#include "alloc_inject.h"

extern "C" {
#include <libavutil/adler32.h>
}

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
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
		std::lock_guard<std::mutex> l(lock);
		gen = g;
		pcm.clear();
		heard = 0;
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
	virtual void setPaused(bool) override {}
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
	std::string line;
	int movies = 0, totalFrames = 0;
	double worstAv = 0;
	std::string worstAvName;
	const auto start = std::chrono::steady_clock::now();
	while (std::getline(t, line))
	{
		if (line.empty() || line[0] == '#')
			continue;
		const std::vector<std::string> f = split(line);
		if (f.size() != 19)
		{
			check(false, "a table row has 19 fields: " + line);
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
		uint32_t adler[3] = {};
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
			}
			if (k == frames - 1)
			{
				std::vector<uint8_t> bgra(size_t(info.width) * info.height * 4, 0);
				check(p->render(bgra.data(), info.width * 4, rtsmovie::PixelFormat::X8R8G8B8, 0, 0, info.width, info.height),
					rel + ": the last frame converted (X8R8G8B8)");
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
	}
	const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
	std::printf("retail %s: %d movie(s), %d frames decoded in %.1f s; the largest sound-to-pictures difference %+.4f s (%s)\n", game.c_str(),
		movies, totalFrames, seconds, worstAv, worstAvName.c_str());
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
	ref.reset();
	std::vector<int16_t> refPcm;
	{
		std::lock_guard<std::mutex> l(refSink->lock);
		refPcm = refSink->pcm;
	}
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
		p->frameGoto(10);
		const int64_t at = clock.t;
		clock.t = at;
		const bool ready = readyNow(*p);
		p->frameDecompress();
		int index = -1, luma = 0;
		uint32_t a = 0;
		p->currentDigest(index, a, luma);
		check(ready && index == 10 && a == digests[10], fmt("frameGoto(10) from frame 41 with the queue full: frame 10 as in order (frame %d)", index));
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
		p->frameGoto(60);
		check(p->frameIndex() == 60 && p->stats().restarts == 1, "frameGoto(60): the current frame is 60");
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
		// Their bytes agree with one another: X8R8G8B8's B G R X against R8G8B8's B G R,
		// R5G6B5 and X1R5G5B5 the top bits of the same values, alpha 255, X1 bit 0.
		long bad = 0, alpha = 0, top = 0;
		for (size_t i = 0; i < size_t(w) * h; ++i)
		{
			const uint8_t *x = &bgra[i * 4], *y = &bgr[i * 3];
			bad += std::abs(x[0] - y[0]) > 1 || std::abs(x[1] - y[1]) > 1 || std::abs(x[2] - y[2]) > 1;
			alpha += x[3] != 255;
			const unsigned v565 = rgb565[i * 2] | (rgb565[i * 2 + 1] << 8), v555 = rgb555[i * 2] | (rgb555[i * 2 + 1] << 8);
			bad += std::abs(int((v565 >> 11) & 31) - int(x[2] >> 3)) > 1 || std::abs(int((v565 >> 5) & 63) - int(x[1] >> 2)) > 1 ||
				std::abs(int(v565 & 31) - int(x[0] >> 3)) > 1;
			bad += std::abs(int((v555 >> 10) & 31) - int(x[2] >> 3)) > 1 || std::abs(int((v555 >> 5) & 31) - int(x[1] >> 3)) > 1 ||
				std::abs(int(v555 & 31) - int(x[0] >> 3)) > 1;
			top += (v555 & 0x8000) != 0;
		}
		check(bad == 0 && alpha == 0 && top == 0, fmt("the four formats agree (%ld differing values, %ld alpha not 255, %ld X1 bits set)", bad, alpha, top));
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
		check(!p->render(box.data(), 10, rtsmovie::PixelFormat::X8R8G8B8, 0, 0, 64, 48), "a pitch too small for the row is refused");
		check(!p->render(nullptr, w * 4, rtsmovie::PixelFormat::X8R8G8B8, 0, 0, w, h), "no buffer: refused");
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

} // namespace

int main(int argc, char **argv)
{
	// (Unbuffered: LeakSanitizer ends the process without flushing stdio.)
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	if (argc >= 4 && std::strcmp(argv[1], "retail") == 0)
		return runRetail(argv[2], argv[3]);
	if (argc >= 3)
	{
		std::string file = argv[2];
		// A path relative to an install: "zh:Data/English/Movies/EA_LOGO.BIK".
		if (file.compare(0, 3, "zh:") == 0)
			file = installOf("zh") + "/" + file.substr(3);
		else if (file.compare(0, 9, "generals:") == 0)
			file = installOf("generals") + "/" + file.substr(9);
		if (std::strcmp(argv[1], "faults") == 0)
			return runFaults(file);
		if (std::strcmp(argv[1], "inject") == 0)
			return runInject(file);
		if (std::strcmp(argv[1], "threads") == 0)
			return runThreads(file);
	}
	std::printf("usage: native_movie_playback_test retail GAME TABLE | faults FILE | inject FILE | threads FILE\n");
	return 2;
}
