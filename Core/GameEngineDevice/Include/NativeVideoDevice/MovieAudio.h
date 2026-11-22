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

// A movie's sound output (native builds, batch 42): what Bink's sound track
// handle was on Windows (BinkSoundUseDirectSound with Miles' DirectSound
// object, TheAudio->getHandleForBink). The native video player
// (NativeVideoPlayer.h) decodes a movie's audio on its decoder thread and
// hands the PCM to a channel; the audio device plays it and reports how much
// was heard, which is the movie's clock (MoviePlayback.h). Plain C++: no
// engine, FFmpeg or OpenAL types, so the OpenAL device implements it without
// FFmpeg and the movie library is tested without the engine.
//
// Threads (the ownership the movie library relies on):
// - queue() and the generation's flush come from the decoder thread or the
//   consumer (the engine's main thread); they only touch the channel's own
//   FIFO under its own lock, never the device.
// - played(), setGain(), setPaused(), flush() come from the consumer.
// - the device moves the FIFO into its output on a thread of its own (the
//   OpenAL device: its refill thread, and update()).
// A channel outlives the device that made it (shared ownership): when the
// device goes away (closeDevice, a provider change, the manager deleted) the
// channel is orphaned: queue() drops the samples, played() answers false, and
// the movie keeps its time by the wall clock.
#pragma once

#include <cstdint>
#include <memory>

namespace rtsmovie
{

class AudioChannel
{
public:
	virtual ~AudioChannel() {}
	/// Interleaved signed 16-bit PCM of the channel's channel count, FRAMES
	/// sample frames, of generation GEN (dropped when the channel was flushed
	/// to a later one). Returns the frames taken (fewer when the FIFO is full,
	/// or none when orphaned).
	virtual int queue(uint32_t gen, const int16_t *pcm, int frames) = 0;
	/// Everything queued and playing forgotten; samples of generations before
	/// GEN are refused from now on; played() counts from 0 again.
	virtual void flush(uint32_t gen) = 0;
	/// The sample frames of the current generation heard so far, and whether
	/// the output is still running (no FIFO starvation counted here: a
	/// starved output just stops advancing). False: no output (orphaned, or
	/// the device refused the channel); the caller keeps its own time.
	virtual bool played(int64_t &frames) = 0;
	/// Frames queued in the FIFO and the output not heard yet.
	virtual int64_t pending() = 0;
	/// Bink's volume (BinkSetVolume): a linear gain.
	virtual void setGain(float gain) = 0;
	virtual void setPaused(bool paused) = 0;
	/// The format the channel was opened with.
	virtual int rate() const = 0;
	virtual int channels() const = 0;
};

/// What an audio device offers the video player (the native counterpart of
/// Bink's sound track handle). Null channel: no output for this movie.
class AudioDevice
{
public:
	virtual ~AudioDevice() {}
	virtual std::shared_ptr<AudioChannel> openMovieChannel(int rate, int channels) = 0;
};

} // namespace rtsmovie
