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

// A Bink movie played the way the engine drives a Bink stream (native builds,
// RTS_BUILD_FFMPEG_VIDEO, batch 42; docs/headless-milestone.md, batch 42):
// FFmpeg's Bink demuxer and decoders (linked from the system, nothing
// vendored) on a decoder thread, the engine's calls on its main thread. Plain
// C++ over FFmpeg: no engine type, so the retail movies are tested without the
// engine (Tests/Native/movie_playback.cpp); NativeVideoPlayer.cpp is the
// engine's VideoStream over it.
//
// Bink's semantics kept (BinkVideoPlayer.cpp over binkw32):
// - open() takes the whole file (BinkOpen's BINKPRELOADALL); only Bink files
//   are accepted (the bink demuxer, the binkvideo / binkaudio decoders);
// - frameIndex() is the current frame, 0 after open (Bink's FrameNum - 1),
//   frameCount() the header's count, constant;
// - isFrameReady() is !BinkWait: the current frame is due by the movie's
//   clock (and decoded); frameDecompress() makes it the frame to draw,
//   render() copies it into a buffer of one of the engine's four formats at
//   an offset (BinkCopyToBuffer), unscaled;
// - frameNext() moves to the next frame; after the last it wraps to frame 0
//   (BinkNextFrame: the window video manager's loops and its
//   "frameIndex() == 0" end test rely on it); frameGoto() goes to a frame,
//   numbered as BinkGoto numbers them (from 1: frameGoto(n) is index n - 1).
//
// Native decisions (Bink's own behaviour where it is known, else stated):
// - The clock is the movie's sound as heard (AudioChannel::played) while it
//   plays, else the wall clock (no sound track, no channel, the channel
//   orphaned, the sound ended before the pictures, or its output stalled for
//   two seconds).
// - A frame shown late (batch 42b): Stepping::Clock moves frameNext() past
//   the frames whose time has gone (never past the last one), so a slow
//   engine keeps the movie in step with its sound and its length in real
//   time; for the engine's loops that only wait for the last frame or the
//   wrap (the intro, window movies, script movies, the score screen).
//   Stepping::Exact moves frameNext() one frame, always (BinkNextFrame's
//   one frame a call): every index is seen, for the loading screens, which
//   act on exact frame numbers (LoadScreen.cpp: moveWindows,
//   activatePieces); a late frame is due at once, so the loop catches up as
//   fast as it runs, and when the pictures fall more than kMaxLagMicros
//   (250 ms) behind the clock, the clock is held (the sound paused) until
//   they reach it: picture and sound never further apart than that, the
//   movie longer in real time when the engine cannot keep its pace.
// - After a restart (the wrap, frameGoto) the sound is paused until the
//   engine asks for a frame again (isFrameReady): a window movie paused on
//   its last frame (WINDOW_PLAY_MOVIE_SHOW_LAST_FRAME) does not play its
//   opening's sound after the wrap. The channel is flushed to the restart's
//   generation before the decoder thread can decode anything of it, and at
//   close (nothing of a closed movie is heard).
// - A file whose data ends (or stops decoding) before the header's frame
//   count: the frames there are shown, then frameNext() jumps to the last
//   index, due at once, so every engine loop "while (frameIndex() <
//   frameCount() - 1)" ends when the data does (Bink's behaviour on such a
//   file is not known).
// - The decoder thread decodes up to a few frames ahead; it owns the FFmpeg
//   demuxer and decoders, the main thread the frames it took (handed over
//   under the queue's lock) and the pixel conversion. The sound goes from the
//   decoder thread into the channel's FIFO (MovieAudio.h).
#pragma once

#include "NativeVideoDevice/MovieAudio.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace rtsmovie
{

struct Info
{
	int width = 0, height = 0;
	int fpsNum = 0, fpsDen = 1;		///< frames per second, as a fraction (29.97 = 30000 / 1001)
	int frameCount = 0;				///< the header's
	bool hasAudio = false;			///< a sound track the decoder plays (the first)
	int audioRate = 0;				///< its sample rate
	int audioChannels = 0;			///< the channel's count: 1 or 2 (more are mixed down to 2)
	int audioTracks = 0;			///< sound tracks in the file
};

/// The engine's VideoBuffer formats (VideoBuffer::Type), as their bytes lie in memory.
enum class PixelFormat
{
	X8R8G8B8,	///< B, G, R, X (alpha written 255)
	R8G8B8,		///< B, G, R
	R5G6B5,		///< 16-bit little endian
	X1R5G5B5,	///< 16-bit little endian, the top bit 0
};

/// A monotonic clock in microseconds (tests replace the wall clock).
class Clock
{
public:
	virtual ~Clock() {}
	virtual int64_t now() = 0;
};

struct Stats
{
	int shown = 0;				///< frames taken by frameDecompress
	int skipped = 0;			///< frames frameNext moved past (late)
	int decoded = 0;			///< video frames the decoder produced (this generation)
	int lastDecoded = -1;		///< the highest frame index decoded (this generation)
	int decodeErrors = 0;		///< packets or frames FFmpeg refused
	bool ended = false;			///< the decoder reached the end of this generation's data
	bool endedEarly = false;	///< ... before the header's last frame
	bool audioEnded = false;	///< the sound track's end was decoded (this generation)
	int64_t audioFrames = 0;	///< sound sample frames decoded (this generation; after frameGoto's skip)
	int64_t audioDropped = 0;	///< ... the channel did not take (FIFO full, orphaned)
	uint32_t audioDigest = 1;	///< adler32 of this generation's decoded sound (signed 16-bit, little endian)
	bool audioClock = false;	///< the last clock reading came from the sound
	int restarts = 0;			///< wraps and gotos
	int fallbacks = 0;			///< times the clock left the sound for the wall clock
	int holds = 0;				///< times the clock (and the sound) waited for late pictures (Stepping::Exact)
	int64_t worstLag = 0;		///< the most the current frame was behind the clock at frameNext, microseconds (Stepping::Exact)
};

/// How frameNext() treats a late frame (the header).
enum class Stepping
{
	Clock,	///< to the frame the clock has reached (frames skipped)
	Exact,	///< one frame, always; the clock held when the pictures are far behind
};

/// Stepping::Exact: the pictures this far behind the clock hold it.
const int64_t kMaxLagMicros = 250000;

class Playback
{
public:
	/// The movie in BYTES (taken). Null and WHY when it is not a Bink file
	/// FFmpeg can decode, or out of memory; nothing is left behind.
	static std::unique_ptr<Playback> open(std::vector<uint8_t> &&bytes, std::string *why);
	~Playback();
	Playback(const Playback &) = delete;
	Playback &operator=(const Playback &) = delete;

	const Info &info() const;
	/// The sound's output (null: none, the wall clock); any time.
	void attachAudio(const std::shared_ptr<AudioChannel> &channel);
	/// The clock (null: the wall clock); before start(). Not owned.
	void setClock(Clock *clock);
	/// Stepping::Clock unless set; before start().
	void setStepping(Stepping stepping);
	/// The decoder thread started; false (WHY) when it cannot be.
	bool start(std::string *why);

	// Bink's stream calls (the consumer's thread).
	int frameIndex() const;
	int frameCount() const;
	bool isFrameReady();
	void frameDecompress();
	/// The frame frameDecompress took, converted into DST (PITCH bytes a row)
	/// at X, Y, at most MAXW x MAXH pixels of it. False: no frame yet, or the
	/// conversion failed (DST untouched).
	bool render(uint8_t *dst, int pitch, PixelFormat format, int x, int y, int maxW, int maxH);
	void frameNext();
	/// BinkGoto's numbering: FRAME from 1 (index FRAME - 1); 0 or less the
	/// first frame, past the count the last.
	void frameGoto(int frame);

	/// Linear gain of the sound (Bink's volume).
	void setGain(float gain);

	Stats stats() const;
	/// The movie's clock in microseconds since this generation's start (the
	/// time of frame 0; frameGoto moves it).
	int64_t clockMicros();
	/// The frame frameDecompress took: its index, the adler32 of its planes
	/// packed as FFmpeg's rawvideo (what `ffmpeg -f framecrc` hashes) and
	/// its brightest luma. False before any frame.
	bool currentDigest(int &index, uint32_t &adler, int &maxLuma) const;
	/// The index of the frame frameDecompress took (-1: none yet, or a
	/// restart since).
	int currentFrame() const;
	/// Blocks until the decoder has frame INDEX (or ended), at most
	/// TIMEOUTMS; tests.
	bool waitDecoded(int index, int timeoutMs);

	struct Impl;

private:
	explicit Playback(Impl *impl);
	Impl *m_impl;
};

/// Test hooks: the Nth call (1-based, counted from the call) of the given
/// role's FFmpeg allocations fails as if FFmpeg answered null. Roles: 0 the
/// open (format, I/O, codecs, packet, frames, resampler), 1 the decoder
/// thread (the frames it hands over), 2 the conversion (render). 0: none.
namespace test
{
void failAllocation(int role, long nth);
long allocations(int role);
void resetAllocations();
} // namespace test

} // namespace rtsmovie
