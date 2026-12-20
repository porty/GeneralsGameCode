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

// The OpenAL Soft platform layer's audio manager (OpenALAudioManager.h). The
// request, playing and fading list handling is MilesAudioManager's, function by
// function, with Miles' handles replaced by OpenAL sources; comments name the
// Miles function each part follows.
#include "Precompiled/PreRTSPortable.h"

#include "OpenALDevice/OpenALAudioManager.h"
#include "OpenALDevice/OpenALAudioFile.h"

#include "Common/AudioAffect.h"
#include "Common/AudioEventInfo.h"
#include "Common/AudioEventRTS.h"
#include "Common/AudioHandleSpecialValues.h"
#include "Common/AudioRequest.h"
#include "Common/AudioSettings.h"
#include "Common/GameCommon.h"
#include "Common/GameSounds.h"
#include "Common/GlobalData.h"
#include "Common/PlayerList.h"
#include "GameClient/DebugDisplay.h"
#include "GameClient/VideoPlayer.h"
#include "GameClient/View.h"

#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>
#include <AL/efx.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

#include "Utility/native_thread_hooks.h"

//-------------------------------------------------------------------------------------------------
enum OpenALPlayingType
{
	OAT_Sample,
	OAT_3DSample,
	OAT_Stream,
	OAT_INVALID
};

enum OpenALPlayingStatus
{
	OAS_Playing,
	OAS_Stopping,	///< is about to be stopped (MilesAudioManager's PS_Stopping)
	OAS_Stopped		///< is about to be released
};

// A decoded sample file in the cache (Miles' OpenAudioFile).
struct OpenALCachedSample
{
	AsciiString m_name;
	ALuint m_buffer;
	UnsignedInt m_bytes;
	UnsignedInt m_openCount;
	Int m_channels;
	// The priority of the event that loaded it (decides eviction), by value: a
	// map's own AudioEventInfos are deleted by reset() while the file stays
	// cached. (MilesAudioManager's cache keeps the AudioEventInfo pointer and
	// reads it after such a reset; see headless-milestone.md.)
	AudioPriority m_priority;
};

namespace {

enum
{
	STREAM_BUFFERS = 4,
	STREAM_BUFFER_FRAMES = 8192,
	// A streamed file is read into memory when it starts (the refill thread
	// reads no File): larger files are not streamed.
	STREAM_FILE_MAX_BYTES = 64 * 1024 * 1024,
	// How often the refill thread services the streams.
	STREAM_PUMP_MSEC = 10,
	// friend_forcePlayAudioEventRTS decodes its file whole, outside the cache:
	// at most this much.
	FORCED_SOUND_MAX_BYTES = 64 * 1024 * 1024
};

}

// A streamed file on its source's buffer queue. Once startStream has handed it
// to the pump, it is used only with the pump's lock held, by the refill thread
// or the main thread (serviceStream, pause, resume, hasMusicTrackCompleted).
struct OpenALStream
{
	OpenALAudioDecoder *m_decoder;	///< over the file in memory
	ALuint m_source;
	ALuint m_buffers[STREAM_BUFFERS];
	Int m_bufferFrames[STREAM_BUFFERS];	///< the frames last queued in each buffer
	ALenum m_format;
	Int m_rate;
	Int m_channels;
	Bool m_loop;			///< music: rewind at the end
	Bool m_ended;			///< the decoder has no more data (and will not loop)
	Bool m_paused;		///< paused: a source that ran dry is not restarted
	Bool m_finished;	///< everything queued has played and nothing is left
	Int m_loops;			///< music: complete passes heard
	Int64 m_framesQueued;		///< frames ever queued on the source
	Int64 m_framesUnqueued;	///< frames of the buffers taken off the queue after playing
	std::deque<Int64> m_loopEnds;	///< where passes end (in m_framesQueued's count), not heard yet
	UnsignedInt m_underruns;
	UnsignedInt m_underrunsReported;
	std::vector<Short> m_scratch;

	OpenALStream() :
		m_decoder(nullptr), m_source(0), m_format(0), m_rate(0), m_channels(0), m_loop(FALSE), m_ended(FALSE),
		m_paused(FALSE), m_finished(FALSE), m_loops(0), m_framesQueued(0), m_framesUnqueued(0), m_underruns(0),
		m_underrunsReported(0)
	{
		memset(m_buffers, 0, sizeof(m_buffers));
		memset(m_bufferFrames, 0, sizeof(m_bufferFrames));
	}
};

namespace {

// Fills the stream's buffer INDEX from its decoder; false when there is nothing
// more to queue. Each end of a pass of a looping stream is recorded where it
// falls (several may fall in one buffer).
Bool fillStreamBuffer(OpenALStream *stream, Int index)
{
	if (stream->m_ended)
		return FALSE;
	const Int channels = stream->m_channels;
	Int filled = 0;
	Bool rewound = FALSE;
	while (filled < STREAM_BUFFER_FRAMES)
	{
		const Int got = stream->m_decoder->read(&stream->m_scratch[size_t(filled) * channels], STREAM_BUFFER_FRAMES - filled);
		if (got > 0)
		{
			filled += got;
			rewound = FALSE;
			continue;
		}
		// The end (or an error): music starts over, unless the file gives nothing at all.
		if (got == 0 && stream->m_loop && !rewound && stream->m_decoder->rewind())
		{
			rewound = TRUE;
			stream->m_loopEnds.push_back(stream->m_framesQueued + filled);
			continue;
		}
		stream->m_ended = TRUE;
		break;
	}
	if (filled == 0)
		return FALSE;
	alBufferData(stream->m_buffers[index], stream->m_format, stream->m_scratch.data(),
		ALsizei(size_t(filled) * channels * sizeof(Short)), stream->m_rate);
	stream->m_bufferFrames[index] = filled;
	stream->m_framesQueued += filled;
	return TRUE;
}

// What Miles' streaming did on its timer thread, with the pump's lock held:
// the passes heard so far counted, played buffers refilled and queued again; a
// source that ran dry with data left is restarted (unless paused), one that has
// played everything has finished. Touches the stream and OpenAL only.
void pumpStream(OpenALStream *stream)
{
	if (stream->m_finished || stream->m_source == 0)
		return;
	const ALuint source = stream->m_source;
	ALint state = 0, offset = 0;
	alGetSourcei(source, AL_SOURCE_STATE, &state);
	alGetSourcei(source, AL_SAMPLE_OFFSET, &offset);
	// What has been heard: a stopped source has played everything queued (a
	// stopped source never keeps unplayed buffers from one pump to the next);
	// otherwise the offset counts from the first buffer still on the queue.
	Int64 heard = stream->m_framesUnqueued;
	if (state == AL_STOPPED)
		heard = stream->m_framesQueued;
	else if (state == AL_PLAYING || state == AL_PAUSED)
		heard += offset;
	while (!stream->m_loopEnds.empty() && stream->m_loopEnds.front() <= heard)
	{
		stream->m_loopEnds.pop_front();
		++stream->m_loops;
	}
	// A paused source that ran dry is refilled when it resumes.
	if (state == AL_STOPPED && stream->m_paused)
		return;
	ALint processed = 0;
	alGetSourcei(source, AL_BUFFERS_PROCESSED, &processed);
	while (processed-- > 0)
	{
		ALuint buffer = 0;
		alSourceUnqueueBuffers(source, 1, &buffer);
		Int index = 0;
		while (index < STREAM_BUFFERS && stream->m_buffers[index] != buffer)
			++index;
		if (index == STREAM_BUFFERS)
			continue;
		stream->m_framesUnqueued += stream->m_bufferFrames[index];
		stream->m_bufferFrames[index] = 0;
		if (fillStreamBuffer(stream, index))
			alSourceQueueBuffers(source, 1, &buffer);
	}
	ALint queued = 0;
	alGetSourcei(source, AL_SOURCE_STATE, &state);
	alGetSourcei(source, AL_BUFFERS_QUEUED, &queued);
	if (state == AL_STOPPED)
	{
		if (queued > 0)
		{
			++stream->m_underruns;
			alSourcePlay(source);
		}
		else
			stream->m_finished = TRUE;
	}
}

} // namespace

// A movie's sound (batch 42; the header's "Movies"): the video player's
// decoder thread queues PCM into the FIFO (its own lock, a leaf: nothing is
// locked inside it), the refill thread and the main thread move it onto the
// source's buffer queue with the pump's lock held (the AL state below is
// used only under that lock). Shared: the video player's stream holds it
// while it plays, the manager while it has a source; the manager deletes the
// source once it is the only holder (update()), or when its device closes
// (orphaned: no source; queue() refuses, played() answers false).
class OpenALMovieChannel : public rtsmovie::AudioChannel
{
public:
	enum
	{
		BUFFERS = 4,
		BUFFER_FRAMES = 2048,		///< 46 ms at 44.1 kHz: the clock's granularity is the source's offset, not this
		FIFO_SECONDS = 4			///< what the FIFO holds before it refuses samples
	};

	OpenALMovieChannel(OpenALAudioManager *owner, std::mutex *pumpLock, Int rate, Int channels) :
		m_owner(owner), m_pumpLock(pumpLock), m_rate(rate), m_channels(channels), m_format(channels == 2 ? AL_FORMAT_STEREO16 : AL_FORMAT_MONO16),
		m_source(0), m_heard(0), m_gain(1.0f), m_paused(FALSE), m_underruns(0), m_underrunsReported(0),
		m_fifoRead(0), m_fifoFrames(0), m_gen(0), m_orphan(FALSE)
	{
		memset(m_buffers, 0, sizeof(m_buffers));
		memset(m_bufferFrames, 0, sizeof(m_bufferFrames));
	}

	// The source and its buffers (the manager, main thread, pump lock held). False: refused.
	Bool create()
	{
		m_fifo.resize(size_t(m_rate) * FIFO_SECONDS * m_channels);
		m_scratch.resize(size_t(BUFFER_FRAMES) * m_channels);
		alGetError();
		alGenSources(1, &m_source);
		if (alGetError() != AL_NO_ERROR)
		{
			m_source = 0;
			return FALSE;
		}
		alGenBuffers(BUFFERS, m_buffers);
		if (alGetError() != AL_NO_ERROR)
		{
			alDeleteSources(1, &m_source);
			m_source = 0;
			memset(m_buffers, 0, sizeof(m_buffers));
			return FALSE;
		}
		alSourcei(m_source, AL_SOURCE_RELATIVE, AL_TRUE);
		alSource3f(m_source, AL_POSITION, 0.0f, 0.0f, 0.0f);
		alSourcef(m_source, AL_ROLLOFF_FACTOR, 0.0f);
		alSourcef(m_source, AL_GAIN, m_gain);
		// The movie's channels to the output's as they are (Bink's DirectSound
		// buffer), not as two sources placed at +-30 degrees.
		if (alIsExtensionPresent("AL_SOFT_direct_channels"))
			alSourcei(m_source, AL_DIRECT_CHANNELS_SOFT, AL_TRUE);
		alGetError();
		return TRUE;
	}

	// The source and its buffers deleted, the channel orphaned (pump lock held).
	void destroy()
	{
		if (m_source)
		{
			alSourceStop(m_source);
			alSourcei(m_source, AL_BUFFER, 0);
			alDeleteSources(1, &m_source);
			alDeleteBuffers(BUFFERS, m_buffers);
		}
		m_source = 0;
		memset(m_buffers, 0, sizeof(m_buffers));
		std::lock_guard<std::mutex> lock(m_fifoLock);
		m_orphan = TRUE;
		m_fifoFrames = 0;
	}

	// Played buffers taken off the queue (their frames heard), the FIFO moved
	// onto free buffers, a source that ran dry with samples to play restarted
	// (pump lock held: the refill thread every STREAM_PUMP_MSEC, the main
	// thread when it reads the clock).
	void service()
	{
		if (m_source == 0)
			return;
		if (m_paused)
		{
			// Paused while the source is not playing (stopped by a flush: the
			// video player pauses a restarted movie until the engine asks for
			// a frame, batch 42b): the samples wait in the FIFO. (Buffers
			// queued on a stopped source count as processed: they would be
			// taken off as heard, the sound lost.)
			ALint state = 0;
			alGetSourcei(m_source, AL_SOURCE_STATE, &state);
			if (state != AL_PAUSED && state != AL_PLAYING)
				return;
		}
		ALint processed = 0;
		alGetSourcei(m_source, AL_BUFFERS_PROCESSED, &processed);
		while (processed-- > 0)
		{
			ALuint buffer = 0;
			alSourceUnqueueBuffers(m_source, 1, &buffer);
			for (Int i = 0; i < BUFFERS; ++i)
			{
				if (m_buffers[i] == buffer)
				{
					m_heard += m_bufferFrames[i];
					m_bufferFrames[i] = 0;
				}
			}
		}
		ALint queued = 0;
		alGetSourcei(m_source, AL_BUFFERS_QUEUED, &queued);
		for (Int i = 0; i < BUFFERS; ++i)
		{
			if (m_bufferFrames[i] != 0)
				continue;
			// A full buffer, or what there is when at most one is queued (the
			// start, an underrun, the movie's end).
			const Int frames = take(queued <= 1 ? 1 : BUFFER_FRAMES);
			if (frames == 0)
				break;
			alBufferData(m_buffers[i], m_format, m_scratch.data(), ALsizei(size_t(frames) * m_channels * sizeof(Short)), m_rate);
			alSourceQueueBuffers(m_source, 1, &m_buffers[i]);
			m_bufferFrames[i] = frames;
			++queued;
		}
		ALint state = 0;
		alGetSourcei(m_source, AL_SOURCE_STATE, &state);
		if (state != AL_PLAYING && state != AL_PAUSED && queued > 0 && !m_paused)
		{
			if (state == AL_STOPPED)
				++m_underruns;
			alSourcePlay(m_source);
		}
	}

	// --- rtsmovie::AudioChannel ---

	virtual int queue(uint32_t gen, const int16_t *pcm, int frames) override
	{
		std::lock_guard<std::mutex> lock(m_fifoLock);
		if (m_orphan || gen != m_gen || frames <= 0)
			return 0;
		const size_t capacity = m_fifo.size() / size_t(m_channels);
		const size_t room = capacity - m_fifoFrames;
		const size_t n = std::min(room, size_t(frames));
		size_t write = (m_fifoRead + m_fifoFrames) % capacity;
		for (size_t done = 0; done < n;)
		{
			const size_t run = std::min(n - done, capacity - write);
			memcpy(&m_fifo[write * m_channels], pcm + done * m_channels, run * m_channels * sizeof(int16_t));
			done += run;
			write = (write + run) % capacity;
		}
		m_fifoFrames += n;
		return int(n);
	}

	virtual void flush(uint32_t gen) override
	{
		if (m_owner == nullptr)
		{
			std::lock_guard<std::mutex> lock(m_fifoLock);
			m_gen = gen;
			return;
		}
		std::lock_guard<std::mutex> pump(*m_pumpLock);
		if (m_source)
		{
			alSourceStop(m_source);
			alSourcei(m_source, AL_BUFFER, 0);	// every buffer off the queue
		}
		memset(m_bufferFrames, 0, sizeof(m_bufferFrames));
		m_heard = 0;
		std::lock_guard<std::mutex> lock(m_fifoLock);
		m_gen = gen;
		m_fifoRead = 0;
		m_fifoFrames = 0;
	}

	virtual bool played(int64_t &frames) override
	{
		if (m_owner == nullptr)
			return false;
		std::lock_guard<std::mutex> pump(*m_pumpLock);
		if (m_source == 0)
			return false;
		service();
		ALint offset = 0, state = 0;
		alGetSourcei(m_source, AL_SOURCE_STATE, &state);
		alGetSourcei(m_source, AL_SAMPLE_OFFSET, &offset);
		frames = m_heard + ((state == AL_PLAYING || state == AL_PAUSED) ? offset : 0);
		return true;
	}

	virtual int64_t pending() override
	{
		int64_t onSource = 0;
		if (m_owner != nullptr)
		{
			std::lock_guard<std::mutex> pump(*m_pumpLock);
			if (m_source)
			{
				ALint offset = 0, state = 0;
				alGetSourcei(m_source, AL_SOURCE_STATE, &state);
				alGetSourcei(m_source, AL_SAMPLE_OFFSET, &offset);
				for (Int i = 0; i < BUFFERS; ++i)
					onSource += m_bufferFrames[i];
				if (state == AL_PLAYING || state == AL_PAUSED)
					onSource -= offset;
				else if (state == AL_STOPPED)
					onSource = 0;	// everything queued was heard (the next service takes it off)
			}
		}
		std::lock_guard<std::mutex> lock(m_fifoLock);
		return onSource + int64_t(m_fifoFrames);
	}

	virtual void setGain(float gain) override
	{
		m_gain = gain;
		if (m_owner == nullptr)
			return;
		std::lock_guard<std::mutex> pump(*m_pumpLock);
		if (m_source)
			alSourcef(m_source, AL_GAIN, gain);
	}

	virtual void setPaused(bool paused) override
	{
		if (m_owner == nullptr)
			return;
		std::lock_guard<std::mutex> pump(*m_pumpLock);
		m_paused = paused;
		if (m_source == 0)
			return;
		ALint state = 0;
		alGetSourcei(m_source, AL_SOURCE_STATE, &state);
		if (paused && state == AL_PLAYING)
			alSourcePause(m_source);
		else if (!paused && state == AL_PAUSED)
			alSourcePlay(m_source);
	}

	virtual int rate() const override { return m_rate; }
	virtual int channels() const override { return m_channels; }

	OpenALAudioManager *m_owner;	///< null once orphaned (main thread)
	std::mutex *m_pumpLock;
	const Int m_rate;
	const Int m_channels;
	const ALenum m_format;
	// Under the pump's lock.
	ALuint m_source;
	ALuint m_buffers[BUFFERS];
	Int m_bufferFrames[BUFFERS];	///< frames on each queued buffer, 0: free
	Int64 m_heard;					///< frames of this generation taken off the queue after playing
	Real m_gain;
	Bool m_paused;
	UnsignedInt m_underruns;
	UnsignedInt m_underrunsReported;
	std::vector<Short> m_scratch;

private:
	// Up to BUFFER_FRAMES frames (at least MINFRAMES, else none) out of the FIFO into m_scratch.
	Int take(Int minFrames)
	{
		std::lock_guard<std::mutex> lock(m_fifoLock);
		if (m_fifoFrames < size_t(minFrames) || m_fifoFrames == 0)
			return 0;
		const size_t capacity = m_fifo.size() / size_t(m_channels);
		const size_t n = std::min(m_fifoFrames, size_t(BUFFER_FRAMES));
		for (size_t done = 0; done < n;)
		{
			const size_t run = std::min(n - done, capacity - m_fifoRead);
			memcpy(&m_scratch[done * m_channels], &m_fifo[m_fifoRead * m_channels], run * m_channels * sizeof(int16_t));
			done += run;
			m_fifoRead = (m_fifoRead + run) % capacity;
		}
		m_fifoFrames -= n;
		return Int(n);
	}

	// Under m_fifoLock.
	std::mutex m_fifoLock;
	std::vector<int16_t> m_fifo;	///< a ring of frames
	size_t m_fifoRead;
	size_t m_fifoFrames;
	uint32_t m_gen;
	Bool m_orphan;
};

// The refill thread: pumps the registered streams every STREAM_PUMP_MSEC while
// there are any. It reads only the streams (files in memory) and OpenAL, never
// the engine; update() pumps them too, and decides what a finished one means.
struct OpenALStreamPump
{
	std::mutex m_lock;
	std::condition_variable m_wake;
	std::thread m_thread;
	std::vector<OpenALStream *> m_streams;
	std::vector<OpenALMovieChannel *> m_movies;	///< the movie channels with a source (batch 42)
	Bool m_stop;
	UnsignedInt m_pumps;	///< services by the thread

	OpenALStreamPump() : m_stop(FALSE), m_pumps(0) {}

	void start()
	{
		if (m_thread.joinable())
			return;
		m_stop = FALSE;
		m_thread = std::thread([this] {
			const rts::NativeThreadScope hooks;	// (the client's alternate signal stack for this thread, batch 39b)
			run();
		});
	}

	void stop()
	{
		if (!m_thread.joinable())
			return;
		{
			std::lock_guard<std::mutex> lock(m_lock);
			m_stop = TRUE;
		}
		m_wake.notify_all();
		m_thread.join();
	}

	void add(OpenALStream *stream)
	{
		{
			std::lock_guard<std::mutex> lock(m_lock);
			m_streams.push_back(stream);
		}
		m_wake.notify_all();
	}

	// After this the thread no longer uses STREAM.
	void remove(OpenALStream *stream)
	{
		std::lock_guard<std::mutex> lock(m_lock);
		for (std::vector<OpenALStream *>::iterator it = m_streams.begin(); it != m_streams.end(); ++it)
		{
			if (*it == stream)
			{
				m_streams.erase(it);
				break;
			}
		}
	}

	void run()
	{
		std::unique_lock<std::mutex> lock(m_lock);
		while (!m_stop)
		{
			if (m_streams.empty() && m_movies.empty())
				m_wake.wait(lock, [this] { return m_stop || !m_streams.empty() || !m_movies.empty(); });
			else
				m_wake.wait_for(lock, std::chrono::milliseconds(STREAM_PUMP_MSEC), [this] { return bool(m_stop); });
			if (m_stop)
				break;
			for (OpenALStream *stream : m_streams)
				pumpStream(stream);
			for (OpenALMovieChannel *movie : m_movies)
				movie->service();
			++m_pumps;
		}
	}
};

// What MilesAudioManager's PlayingAudio is.
struct OpenALPlayingAudio
{
	RefCountPtr<DynamicAudioEventRTS> m_audioEventRTS;
	ALuint m_source;
	OpenALCachedSample *m_file;
	OpenALStream *m_stream;
	OpenALPlayingType m_type;
	OpenALPlayingStatus m_status;
	Short m_framesFaded;
	Bool m_fade;
	Bool m_rerequestOnNextUpdate;
	Bool m_requestStop;	///< let it finish, but do not loop again
	Bool m_paused;
	Real m_gain;

	OpenALPlayingAudio() :
		m_audioEventRTS(nullptr), m_source(0), m_file(nullptr), m_stream(nullptr), m_type(OAT_INVALID),
		m_status(OAS_Playing), m_framesFaded(0), m_fade(FALSE), m_rerequestOnNextUpdate(FALSE), m_requestStop(FALSE),
		m_paused(FALSE), m_gain(0.0f)
	{
	}

	Bool isPlaying() const { return m_status == OAS_Playing; }
	Bool isPlayingOrRequested() const { return m_status == OAS_Playing || m_rerequestOnNextUpdate; }
	AudioType soundType() const { return m_audioEventRTS->getAudioEventInfo()->m_soundType; }
};

namespace {

// ALC_SOFT_loopback and ALC_EXT_EFX entry points (extensions: through the proc address).
LPALCLOOPBACKOPENDEVICESOFT s_alcLoopbackOpenDevice = nullptr;
LPALCISRENDERFORMATSUPPORTEDSOFT s_alcIsRenderFormatSupported = nullptr;
LPALCRENDERSAMPLESSOFT s_alcRenderSamples = nullptr;
LPALGENFILTERS s_alGenFilters = nullptr;
LPALDELETEFILTERS s_alDeleteFilters = nullptr;
LPALFILTERI s_alFilteri = nullptr;
LPALFILTERF s_alFilterf = nullptr;

ALenum formatFor(Int channels)
{
	return channels == 2 ? AL_FORMAT_STEREO16 : AL_FORMAT_MONO16;
}

} // namespace

//-------------------------------------------------------------------------------------------------
OpenALAudioManager::OpenALAudioManager() :
	m_device(nullptr), m_context(nullptr), m_loopback(FALSE), m_loopbackRate(0), m_efx(FALSE), m_lowPassFilter(0),
	m_selectedProvider(PROVIDER_ERROR), m_speakerType(0), m_numStreams(0), m_pump(NEW OpenALStreamPump), m_cacheBytes(0)
{
	memset(&m_stats, 0, sizeof(m_stats));
}

OpenALAudioManager::~OpenALAudioManager()
{
	closeDevice();
	delete m_pump;
	// Requests made after the last update (AudioManagerDummy's reason).
	removeAllAudioRequests();
}

#if defined(RTS_DEBUG)
void OpenALAudioManager::audioDebugDisplay(DebugDisplayInterface *dd, void *, FILE *fp)
{
	const char *device = m_device ? "open" : "closed";
	if (dd)
	{
		dd->printf("OpenAL device %s: 2D %u/%u, 3D %u/%u, streams %u, fading %u, cache %u bytes\n", device,
			getNumAvailable2DSamples(), getNum2DSamples(), getNumAvailable3DSamples(), getNum3DSamples(),
			getPlayingStreamCount(), getFadingCount(), m_cacheBytes);
	}
	if (fp)
	{
		fprintf(fp, "OpenAL device %s: 2D %u/%u, 3D %u/%u, streams %u, fading %u, cache %u bytes\n", device,
			getNumAvailable2DSamples(), getNum2DSamples(), getNumAvailable3DSamples(), getNum3DSamples(),
			getPlayingStreamCount(), getFadingCount(), m_cacheBytes);
		const PlayingList *lists[] = { &m_playingSounds, &m_playing3DSounds, &m_playingStreams, &m_fadingAudio };
		for (const PlayingList *list : lists)
			for (const OpenALPlayingAudio *playing : *list)
				fprintf(fp, "  %s (%s)\n", playing->m_audioEventRTS->getEventName().str(),
					playing->m_audioEventRTS->getFilename().str());
	}
}
#endif

//-------------------------------------------------------------------------------------------------
// MilesAudioManager::init: the audio INI, then the device.
void OpenALAudioManager::init()
{
	AudioManager::init();
	openDevice();
}

void OpenALAudioManager::postProcessLoad()
{
	AudioManager::postProcessLoad();
}

// MilesAudioManager::reset.
void OpenALAudioManager::reset()
{
	AudioManager::reset();
	stopAllAudioImmediately();
	removeAllAudioRequests();
	// After the two above: sounds pointing to the temporary AudioEventInfos must
	// be gone before the infos are.
	removeLevelSpecificAudioEventInfos();
}

// MilesAudioManager::update, with the completion polling Miles' timer thread did.
void OpenALAudioManager::update()
{
	// AudioManager::update places the listener from the tactical view; without
	// one (no client yet, the tests) the listener stays where it was put.
	if (TheTacticalView)
		AudioManager::update();
	setDeviceListenerPosition();
	pollSources();
	processRequestList();
	processPlayingList();
	processFadingList();
	releaseForcePlayed(FALSE);
	reapMovieChannels(FALSE);
}

//-------------------------------------------------------------------------------------------------
// Movies (batch 42; the header's "Movies").
void *OpenALAudioManager::getHandleForBink()
{
	return m_context ? static_cast<void *>(static_cast<rtsmovie::AudioDevice *>(this)) : nullptr;
}

std::shared_ptr<rtsmovie::AudioChannel> OpenALAudioManager::openMovieChannel(int rate, int channels)
{
	if (m_context == nullptr || rate < 1000 || rate > 192000 || (channels != 1 && channels != 2))
		return nullptr;
	try
	{
		std::shared_ptr<OpenALMovieChannel> channel = std::make_shared<OpenALMovieChannel>(this, &m_pump->m_lock, rate, channels);
		m_movieChannels.reserve(m_movieChannels.size() + 1);
		{
			// (The refill thread walks m_movies: grown under its lock, batch
			// 42's TSan run found the reserve outside it.)
			std::lock_guard<std::mutex> lock(m_pump->m_lock);
			m_pump->m_movies.reserve(m_pump->m_movies.size() + 1);
			if (!channel->create())
			{
				++m_stats.alErrors;
				return nullptr;
			}
			m_pump->m_movies.push_back(channel.get());
		}
		m_pump->m_wake.notify_all();
		m_movieChannels.push_back(channel);
		++m_stats.movieChannels;
		return channel;
	}
	catch (const std::exception &)
	{
		// (Out of memory: the movie plays without its sound.)
		return nullptr;
	}
}

// The channels the video player let go of (ALL: every one, the device is
// closing) lose their source; the others stay. Main thread.
void OpenALAudioManager::reapMovieChannels(Bool all)
{
	for (size_t i = 0; i < m_movieChannels.size();)
	{
		OpenALMovieChannel *channel = m_movieChannels[i].get();
		{
			std::lock_guard<std::mutex> lock(m_pump->m_lock);
			m_stats.movieUnderruns += channel->m_underruns - channel->m_underrunsReported;
			channel->m_underrunsReported = channel->m_underruns;
		}
		if (!all && m_movieChannels[i].use_count() > 1)
		{
			++i;
			continue;
		}
		{
			std::lock_guard<std::mutex> lock(m_pump->m_lock);
			m_pump->m_movies.erase(std::remove(m_pump->m_movies.begin(), m_pump->m_movies.end(), channel), m_pump->m_movies.end());
			channel->destroy();
		}
		channel->m_owner = nullptr;
		m_movieChannels.erase(m_movieChannels.begin() + i);
	}
}

//-------------------------------------------------------------------------------------------------
void OpenALAudioManager::checkError(const char *where)
{
	if (m_context == nullptr)
		return;
	const ALenum error = alGetError();
	if (error != AL_NO_ERROR)
	{
		++m_stats.alErrors;
		DEBUG_LOG(("OpenALAudioManager: OpenAL error 0x%x in %s", error, where));
	}
}

//-------------------------------------------------------------------------------------------------
// MilesAudioManager::stopAudio.
void OpenALAudioManager::stopAudio(AudioAffect which)
{
	if (BitIsSet(which, AudioAffect_Sound))
		for (OpenALPlayingAudio *playing : m_playingSounds)
			stopPlayingAudio(playing);
	if (BitIsSet(which, AudioAffect_Sound3D))
		for (OpenALPlayingAudio *playing : m_playing3DSounds)
			stopPlayingAudio(playing);
	if (BitIsSet(which, AudioAffect_Speech | AudioAffect_Music))
	{
		for (OpenALPlayingAudio *playing : m_playingStreams)
		{
			const AudioAffect kind = playing->soundType() == AT_Music ? AudioAffect_Music : AudioAffect_Speech;
			if (BitIsSet(which, kind))
				stopPlayingAudio(playing);
		}
	}
}

// MilesAudioManager::pauseAudio: playing sources pause (AIL_stop_sample keeps
// the position), and pending play requests are dropped. A sample whose source
// has already ended (not polled yet) is not paused: it completes at the next
// update, as Miles' sample had called back. A stream is paused even when its
// source ran dry, so that it is not refilled and restarted meanwhile.
void OpenALAudioManager::pauseAudio(AudioAffect which)
{
	auto pause = [this](OpenALPlayingAudio *playing) {
		if (!playing->isPlaying() || playing->m_source == 0 || playing->m_paused)
			return;
		std::unique_lock<std::mutex> lock(m_pump->m_lock, std::defer_lock);
		if (playing->m_stream)
			lock.lock();	// the refill thread restarts sources that ran dry
		ALint state = 0;
		alGetSourcei(playing->m_source, AL_SOURCE_STATE, &state);
		if (state == AL_PLAYING)
		{
			alSourcePause(playing->m_source);
			playing->m_paused = TRUE;
		}
		else if (playing->m_stream && state == AL_STOPPED)
			playing->m_paused = TRUE;
		if (playing->m_stream)
			playing->m_stream->m_paused = playing->m_paused;
	};
	if (BitIsSet(which, AudioAffect_Sound))
		for (OpenALPlayingAudio *playing : m_playingSounds)
			pause(playing);
	if (BitIsSet(which, AudioAffect_Sound3D))
		for (OpenALPlayingAudio *playing : m_playing3DSounds)
			pause(playing);
	if (BitIsSet(which, AudioAffect_Speech | AudioAffect_Music))
	{
		for (OpenALPlayingAudio *playing : m_playingStreams)
		{
			const AudioAffect kind = playing->soundType() == AT_Music ? AudioAffect_Music : AudioAffect_Speech;
			if (BitIsSet(which, kind))
				pause(playing);
		}
	}
	checkError("pauseAudio");

	for (std::list<AudioRequest *>::iterator ait = m_audioRequests.begin(); ait != m_audioRequests.end(); )
	{
		AudioRequest *req = *ait;
		if (req->m_request == AR_Play)
		{
			deleteInstance(req);
			ait = m_audioRequests.erase(ait);
		}
		else
			++ait;
	}
}

// MilesAudioManager::resumeAudio: only a source that was paused plays on (as
// AIL_resume_sample, which does not restart an ended sample); a stopped stream
// is refilled and restarted, or completes, at the next update.
void OpenALAudioManager::resumeAudio(AudioAffect which)
{
	auto resume = [this](OpenALPlayingAudio *playing) {
		if (!playing->isPlaying() || !playing->m_paused)
			return;
		playing->m_paused = FALSE;
		if (playing->m_source == 0)
			return;
		std::unique_lock<std::mutex> lock(m_pump->m_lock, std::defer_lock);
		if (playing->m_stream)
		{
			lock.lock();
			playing->m_stream->m_paused = FALSE;
		}
		ALint state = 0;
		alGetSourcei(playing->m_source, AL_SOURCE_STATE, &state);
		if (state == AL_PAUSED)
			alSourcePlay(playing->m_source);
	};
	if (BitIsSet(which, AudioAffect_Sound))
		for (OpenALPlayingAudio *playing : m_playingSounds)
			resume(playing);
	if (BitIsSet(which, AudioAffect_Sound3D))
		for (OpenALPlayingAudio *playing : m_playing3DSounds)
			resume(playing);
	if (BitIsSet(which, AudioAffect_Speech | AudioAffect_Music))
	{
		for (OpenALPlayingAudio *playing : m_playingStreams)
		{
			const AudioAffect kind = playing->soundType() == AT_Music ? AudioAffect_Music : AudioAffect_Speech;
			if (BitIsSet(which, kind))
				resume(playing);
		}
	}
	checkError("resumeAudio");
}

void OpenALAudioManager::pauseAmbient(Bool)
{
	// As MilesAudioManager: nothing.
}

//-------------------------------------------------------------------------------------------------
// MilesAudioManager::playAudioEvent.
void OpenALAudioManager::playAudioEvent(AudioRequest *req)
{
	AudioEventRTS *event = req->m_pendingEvent.Peek();
	const AudioEventInfo *info = event->getAudioEventInfo();
	if (!info)
		return;

	const AudioHandle handleToKill = event->getHandleToKill();
	OpenALPlayingAudio *newPlaying = allocatePlayingAudio();
	newPlaying->m_requestStop = req->m_requestStop;
	newPlaying->m_audioEventRTS = req->m_pendingEvent;

	// The playing sound HANDLETOKILL names in LIST is stopped to make room; a
	// request with a handle to kill plays only if that sound was found.
	auto replace = [this, handleToKill](PlayingList &list) {
		if (!handleToKill)
			return TRUE;
		for (OpenALPlayingAudio *playing : list)
		{
			if (playing->m_audioEventRTS && playing->m_audioEventRTS->getPlayingHandle() == handleToKill)
			{
				stopPlayingAudio(playing);
				return TRUE;
			}
		}
		return FALSE;
	};

	switch (info->m_soundType)
	{
		case AT_Music:
		case AT_Streaming:
		{
			if (info->m_soundType == AT_Streaming && event->getUninterruptible())
				stopAllSpeech();
			newPlaying->m_type = OAT_Stream;
			if (replace(m_playingStreams) && startStream(newPlaying))
			{
				if (info->m_soundType == AT_Streaming && event->getUninterruptible())
					setDisallowSpeech(TRUE);
				m_playingStreams.push_back(newPlaying);
				newPlaying = nullptr;
			}
			break;
		}

		case AT_SoundEffect:
		{
			const Bool positional = event->isPositionalAudio();
			PlayingList &list = positional ? m_playing3DSounds : m_playingSounds;
			std::vector<UnsignedInt> &available = positional ? m_available3D : m_available2D;
			newPlaying->m_type = positional ? OAT_3DSample : OAT_Sample;
			if (replace(list))
			{
				// No free source: kill the lowest priority sound if it is lower than this one.
				if (available.empty())
					killLowestPrioritySoundImmediately(event);
				// (A killed sound's source is back in its pool at once, as Miles' handle.)
				if (!available.empty())
				{
					newPlaying->m_source = available.back();
					available.pop_back();
					if (startSample(newPlaying))
					{
						list.push_back(newPlaying);
						newPlaying = nullptr;
					}
				}
			}
			break;
		}

		default:
			break;
	}

	// Not played: released now.
	if (newPlaying)
	{
		stopPlayingAudio(newPlaying);
		releasePlayingAudio(newPlaying);
	}
}

// MilesAudioManager::stopAudioEvent.
void OpenALAudioManager::stopAudioEvent(AudioHandle handle)
{
	if (handle == AHSV_StopTheMusic || handle == AHSV_StopTheMusicFade)
	{
		for (OpenALPlayingAudio *playing : m_playingStreams)
		{
			if (playing->soundType() != AT_Music)
				continue;
			if (handle == AHSV_StopTheMusicFade)
				playing->m_fade = TRUE;
			else
				stopPlayingAudio(playing);
		}
		return;
	}

	// A request not processed yet: a sound effect stops after its current portion, others are dropped.
	for (std::list<AudioRequest *>::iterator it = m_audioRequests.begin(); it != m_audioRequests.end(); ++it)
	{
		AudioRequest *req = *it;
		if (req->m_pendingEvent && req->m_pendingEvent->getPlayingHandle() == handle)
		{
			if (req->m_pendingEvent->getAudioEventInfo()->m_soundType == AT_SoundEffect)
				req->m_requestStop = true;
			else
			{
				deleteInstance(req);
				m_audioRequests.erase(it);
			}
			return;
		}
	}

	for (OpenALPlayingAudio *playing : m_playingStreams)
	{
		if (playing->m_audioEventRTS->getPlayingHandle() == handle)
		{
			stopPlayingAudio(playing);
			return;
		}
	}
	for (PlayingList *list : { &m_playingSounds, &m_playing3DSounds })
	{
		for (OpenALPlayingAudio *playing : *list)
		{
			if (playing->m_audioEventRTS->getPlayingHandle() == handle)
			{
				playing->m_requestStop = TRUE;
				if (playing->m_source && m_context)
					alSourcei(playing->m_source, AL_LOOPING, AL_FALSE);
				return;
			}
		}
	}
}

// MilesAudioManager::killAudioEventImmediately.
void OpenALAudioManager::killAudioEventImmediately(AudioHandle audioEvent)
{
	for (std::list<AudioRequest *>::iterator ait = m_audioRequests.begin(); ait != m_audioRequests.end(); ++ait)
	{
		AudioRequest *req = *ait;
		if (req->m_pendingEvent && req->m_pendingEvent->getPlayingHandle() == audioEvent)
		{
			deleteInstance(req);
			m_audioRequests.erase(ait);
			return;
		}
	}
	for (PlayingList *list : { &m_playing3DSounds, &m_playingSounds, &m_playingStreams })
	{
		for (OpenALPlayingAudio *playing : *list)
		{
			if (playing->m_audioEventRTS->getPlayingHandle() == audioEvent)
			{
				stopPlayingAudio(playing);
				return;
			}
		}
	}
}

//-------------------------------------------------------------------------------------------------
OpenALPlayingAudio *OpenALAudioManager::allocatePlayingAudio()
{
	return NEW OpenALPlayingAudio;
}

// MilesAudioManager::releaseMilesHandles: the source back to its pool (samples)
// or deleted with its buffers (streams).
void OpenALAudioManager::releaseSource(OpenALPlayingAudio *playing)
{
	// The refill thread lets go of the stream first.
	if (playing->m_stream)
		m_pump->remove(playing->m_stream);
	if (playing->m_source && m_context)
	{
		alSourceStop(playing->m_source);
		alSourcei(playing->m_source, AL_BUFFER, 0);
		if (m_efx)
			alSourcei(playing->m_source, AL_DIRECT_FILTER, AL_FILTER_NULL);
	}
	switch (playing->m_type)
	{
		case OAT_Sample:
			if (playing->m_source)
				m_available2D.push_back(playing->m_source);
			break;
		case OAT_3DSample:
			if (playing->m_source)
				m_available3D.push_back(playing->m_source);
			break;
		case OAT_Stream:
			if (playing->m_source && m_context)
				alDeleteSources(1, &playing->m_source);
			if (OpenALStream *stream = playing->m_stream)
			{
				if (m_context)
					alDeleteBuffers(STREAM_BUFFERS, stream->m_buffers);
				delete stream->m_decoder;
				delete stream;
				playing->m_stream = nullptr;
				// The speech lock ends when the stream that set it is released (upstream's #3600).
				if (playing->soundType() == AT_Streaming && playing->m_audioEventRTS->getUninterruptible())
					setDisallowSpeech(FALSE);
			}
			break;
		default:
			break;
	}
	playing->m_source = 0;
	playing->m_paused = FALSE;
	playing->m_type = OAT_INVALID;
	checkError("releaseSource");
}

// MilesAudioManager::stopPlayingAudio.
void OpenALAudioManager::stopPlayingAudio(OpenALPlayingAudio *playing)
{
	if (playing->m_status == OAS_Stopped)
		return;
	playing->m_status = OAS_Stopped;
	releaseSource(playing);
	playing->m_rerequestOnNextUpdate = FALSE;
}

// MilesAudioManager::releasePlayingAudio.
void OpenALAudioManager::releasePlayingAudio(OpenALPlayingAudio *playing)
{
	DEBUG_ASSERTCRASH(playing->m_status == OAS_Stopped, ("OpenALPlayingAudio must be stopped by now"));
	DEBUG_ASSERTCRASH(playing->m_type == OAT_INVALID, ("OpenALPlayingAudio must be invalidated by now"));
	if (playing->m_file)
	{
		closeSample(playing->m_file);
		playing->m_file = nullptr;
	}
	delete playing;
}

void OpenALAudioManager::releaseStoppedIn(PlayingList &list)
{
	for (PlayingList::iterator it = list.begin(); it != list.end(); )
	{
		if ((*it)->m_status == OAS_Stopped)
		{
			releasePlayingAudio(*it);
			it = list.erase(it);
		}
		else
			++it;
	}
}

// MilesAudioManager::rerequestPlayingAudio.
void OpenALAudioManager::rerequestPlayingAudio(OpenALPlayingAudio *playing)
{
	AudioRequest *req = allocateAudioRequest();
	req->m_pendingEvent = playing->m_audioEventRTS;
	req->m_requiresCheckForSample = true;
	req->m_requestStop = playing->m_requestStop;
	appendAudioRequest(req);
}

OpenALPlayingAudio *OpenALAudioManager::findActiveMusic(const AsciiString *trackName) const
{
	for (OpenALPlayingAudio *playing : m_playingStreams)
	{
		if (!playing->isPlaying() || playing->m_fade || playing->soundType() != AT_Music)
			continue;
		if (trackName && *trackName != playing->m_audioEventRTS->getEventName())
			continue;
		return playing;
	}
	return nullptr;
}

OpenALPlayingAudio *OpenALAudioManager::findPlaying(AudioHandle handle) const
{
	for (const PlayingList *list : { &m_playingSounds, &m_playing3DSounds, &m_playingStreams, &m_fadingAudio })
		for (OpenALPlayingAudio *playing : *list)
			if (playing->isPlaying() && playing->m_audioEventRTS->getPlayingHandle() == handle)
				return playing;
	return nullptr;
}

// MilesAudioManager::stopAllAudioImmediately.
void OpenALAudioManager::stopAllAudioImmediately()
{
	for (PlayingList *list : { &m_playingSounds, &m_playing3DSounds, &m_playingStreams, &m_fadingAudio })
	{
		for (OpenALPlayingAudio *playing : *list)
			stopPlayingAudio(playing);
		releaseStoppedIn(*list);
	}
	releaseForcePlayed(TRUE);
}

void OpenALAudioManager::stopAllSpeech()
{
	for (OpenALPlayingAudio *playing : m_playingStreams)
		if (playing->soundType() == AT_Streaming)
			stopPlayingAudio(playing);
}

//-------------------------------------------------------------------------------------------------
// MilesAudioManager::getEffectiveVolume.
Real OpenALAudioManager::getEffectiveVolume(AudioEventRTS *event) const
{
	Real volume = event->getVolume() * event->getVolumeShift();
	switch (event->getAudioEventInfo()->m_soundType)
	{
		case AT_Music:
			volume *= m_musicVolume;
			break;
		case AT_Streaming:
			volume *= m_speechVolume;
			break;
		case AT_SoundEffect:
			if (event->isPositionalAudio())
			{
				volume *= m_sound3DVolume;
				const Coord3D *pos = event->getCurrentPosition();
				if (pos)
				{
					Coord3D distance = m_listenerPosition;
					distance.sub(*pos);
					Real objMinDistance, objMaxDistance;
					if (event->getAudioEventInfo()->m_type & ST_GLOBAL)
					{
						objMinDistance = m_audioSettings->m_globalMinRange;
						objMaxDistance = m_audioSettings->m_globalMaxRange;
					}
					else
					{
						objMinDistance = event->getAudioEventInfo()->m_minDistance;
						objMaxDistance = event->getAudioEventInfo()->m_maxDistance;
					}
					const Real objDistance = distance.length();
					if (objDistance >= objMaxDistance)
						volume = 0.0f;
					else if (m_audioSettings->m_use3DSoundRangeVolumeFade && objDistance > objMinDistance)
					{
						Real attenuation = (objDistance - objMinDistance) / (objMaxDistance - objMinDistance);
						attenuation = pow(attenuation, m_audioSettings->m_3DSoundRangeVolumeFadeExponent);
						volume *= 1.0f - attenuation;
					}
				}
			}
			else
				volume *= m_soundVolume;
			break;
		default:
			break;
	}
	return volume;
}

void OpenALAudioManager::applyVolume(OpenALPlayingAudio *playing, Real volume)
{
	// AL_GAIN is linear, as Miles' volumes; it must not be negative.
	playing->m_gain = volume < 0.0f ? 0.0f : volume;
	if (playing->m_source)
		alSourcef(playing->m_source, AL_GAIN, playing->m_gain);
}

// MilesAudioManager::adjustPlayingVolume.
void OpenALAudioManager::adjustPlayingVolume(OpenALPlayingAudio *playing)
{
	applyVolume(playing, getEffectiveVolume(playing->m_audioEventRTS.Peek()));
}

Bool OpenALAudioManager::isOnScreen(const Coord3D *pos) const
{
	if (TheTacticalView == nullptr)
		return TRUE;
	ICoord2D screen;
	return TheTacticalView->worldToScreen(pos, &screen);
}

// MilesAudioManager::initFilters3D's occlusion: off-screen 3D sounds with a
// LowPassCutoff lose that share of their high frequencies.
void OpenALAudioManager::applyLowPass(OpenALPlayingAudio *playing, const Coord3D *pos)
{
	if (!m_efx || playing->m_source == 0)
		return;
	const Real lowPass = playing->m_audioEventRTS->getAudioEventInfo()->m_lowPassFreq;
	if (lowPass > 0.0f && !isOnScreen(pos))
	{
		s_alFilterf(m_lowPassFilter, AL_LOWPASS_GAIN, 1.0f);
		s_alFilterf(m_lowPassFilter, AL_LOWPASS_GAINHF, lowPass < 1.0f ? lowPass : 1.0f);
		alSourcei(playing->m_source, AL_DIRECT_FILTER, ALint(m_lowPassFilter));
	}
	else
		alSourcei(playing->m_source, AL_DIRECT_FILTER, AL_FILTER_NULL);
}

//-------------------------------------------------------------------------------------------------
namespace {

// A permanent loop (LoopCount 0) of one file, without delay, attack or decay
// (the ambient loops): the source loops itself, so there is no gap between
// passes (completion is only polled each update, where Miles called back at
// once). A stop request ends the looping, and the current pass finishes.
Bool isSeamlessLoop(AudioEventRTS *event)
{
	const AudioEventInfo *info = event->getAudioEventInfo();
	return info->isPermanentSound() && info->m_sounds.size() == 1 && info->m_delayMin == 0 && info->m_delayMax == 0
		&& info->m_attackSounds.empty() && info->m_decaySounds.empty() && event->getNextPlayPortion() == PP_Sound;
}

} // namespace

// MilesAudioManager::playSample / playSample3D: the event's next portion (attack,
// sound or decay) from the cache on the playing audio's source.
Bool OpenALAudioManager::startSample(OpenALPlayingAudio *playing)
{
	AudioEventRTS *event = playing->m_audioEventRTS.Peek();
	const Bool is3D = playing->m_type == OAT_3DSample;
	const Coord3D *pos = is3D ? event->getCurrentPosition() : nullptr;
	if (is3D && pos == nullptr)
		return FALSE;
	OpenALCachedSample *file = openSample(event);
	if (file == nullptr)
		return FALSE;
	playing->m_file = file;

	const ALuint source = playing->m_source;
	alSourceStop(source);
	alSourcei(source, AL_BUFFER, ALint(file->m_buffer));
	alSourcei(source, AL_LOOPING, isSeamlessLoop(event) && !playing->m_requestStop ? AL_TRUE : AL_FALSE);
	applyVolume(playing, getEffectiveVolume(event));
	// The pitch shift: MilesAudioManager::initFilters3D set a 3D sample's rate
	// after its file, so it applied; initFilters set a 2D sample's rate before
	// AIL_set_sample_file, which resets the rate to the file's (measured on the
	// retail mss32.dll: Tests/Native/Reference/miles_lengths), so 2D sounds
	// played unshifted.
	const Real pitchShift = event->getPitchShift();
	alSourcef(source, AL_PITCH, is3D && pitchShift > 0.0f ? pitchShift : 1.0f);
	if (is3D)
	{
		const AudioEventInfo *info = event->getAudioEventInfo();
		const Bool global = (info->m_type & ST_GLOBAL) != 0;
		const Real minDistance = global ? Real(m_audioSettings->m_globalMinRange) : info->m_minDistance;
		const Real maxDistance = global ? Real(m_audioSettings->m_globalMaxRange) : info->m_maxDistance;
		alSourcef(source, AL_REFERENCE_DISTANCE, minDistance > 0.0f ? minDistance : 1.0f);
		alSourcef(source, AL_MAX_DISTANCE, maxDistance > minDistance ? maxDistance : minDistance + 1.0f);
		alSource3f(source, AL_POSITION, pos->x, pos->y, pos->z);
		applyLowPass(playing, pos);
	}
	alSourcePlay(source);
	checkError("startSample");
	++m_stats.samplesStarted;
	return TRUE;
}

// MilesAudioManager's AIL_open_stream and playStream: the file streamed through
// a buffer queue; music loops.
Bool OpenALAudioManager::startStream(OpenALPlayingAudio *playing)
{
	if (m_context == nullptr)
		return FALSE;
	AudioEventRTS *event = playing->m_audioEventRTS.Peek();
	const char *why = nullptr;
	OpenALAudioDecoder *decoder = OpenALAudioDecoder::openInMemory(event->getFilename().str(), STREAM_FILE_MAX_BYTES, &why);
	if (decoder == nullptr)
	{
		++m_stats.decodeFailures;
		DEBUG_LOG(("OpenALAudioManager: cannot stream '%s': %s", event->getFilename().str(), why ? why : "?"));
		return FALSE;
	}
	OpenALStream *stream = NEW OpenALStream;
	stream->m_decoder = decoder;
	stream->m_format = formatFor(decoder->getChannels());
	stream->m_rate = decoder->getRate();
	stream->m_channels = decoder->getChannels();
	stream->m_loop = playing->soundType() == AT_Music;
	stream->m_scratch.resize(size_t(STREAM_BUFFER_FRAMES) * stream->m_channels);
	playing->m_stream = stream;

	checkError("startStream");
	ALuint source = 0;
	alGenSources(1, &source);
	if (alGetError() != AL_NO_ERROR)
	{
		++m_stats.alErrors;
		DEBUG_LOG(("OpenALAudioManager: no source for the stream '%s'", event->getFilename().str()));
		return FALSE;	// the caller releases the stream
	}
	playing->m_source = source;
	stream->m_source = source;
	alGenBuffers(STREAM_BUFFERS, stream->m_buffers);
	alSourcei(source, AL_SOURCE_RELATIVE, AL_TRUE);
	alSource3f(source, AL_POSITION, 0.0f, 0.0f, 0.0f);
	alSourcef(source, AL_ROLLOFF_FACTOR, 0.0f);
	applyVolume(playing, getEffectiveVolume(event));
	Int queued = 0;
	for (Int i = 0; i < STREAM_BUFFERS; ++i)
	{
		if (!fillStreamBuffer(stream, i))
			break;
		alSourceQueueBuffers(source, 1, &stream->m_buffers[i]);
		++queued;
	}
	if (queued == 0)
	{
		++m_stats.decodeFailures;
		return FALSE;
	}
	alSourcePlay(source);
	checkError("startStream");
	++m_stats.streamsStarted;
	// From here on the refill thread services it too.
	m_pump->add(stream);
	return TRUE;
}

// The stream pumped (as the refill thread does), and, once it has played
// everything, MilesAudioManager's completion.
void OpenALAudioManager::serviceStream(OpenALPlayingAudio *playing)
{
	OpenALStream *stream = playing->m_stream;
	if (stream == nullptr || playing->m_source == 0)
		return;
	Bool finished;
	UnsignedInt underruns;
	{
		std::lock_guard<std::mutex> lock(m_pump->m_lock);
		pumpStream(stream);
		finished = stream->m_finished;
		underruns = stream->m_underruns - stream->m_underrunsReported;
		stream->m_underrunsReported = stream->m_underruns;
	}
	m_stats.streamUnderruns += underruns;
	if (finished)
		completed(playing);
	checkError("serviceStream");
}

// The ended portion's buffer off its (stopped) source, then its file closed: a
// closed file may be evicted at once, by the next portion's openSample, and
// OpenAL refuses to delete a buffer still attached to a source.
void OpenALAudioManager::closePortion(OpenALPlayingAudio *playing)
{
	if (playing->m_source && m_context)
	{
		alSourceStop(playing->m_source);
		alSourcei(playing->m_source, AL_BUFFER, 0);
	}
	closeSample(playing->m_file);
	playing->m_file = nullptr;
}

// MilesAudioManager::startNextLoop.
Bool OpenALAudioManager::startNextLoop(OpenALPlayingAudio *playing)
{
	closePortion(playing);
	if (!playing->isPlaying() || playing->m_requestStop)
		return FALSE;
	if (playing->m_audioEventRTS->hasMoreLoops())
	{
		playing->m_audioEventRTS->generateFilename();
		if (playing->m_audioEventRTS->getDelay() > MSEC_PER_LOGICFRAME_REAL)
		{
			// Played again after its delay, through a new request.
			playing->m_rerequestOnNextUpdate = TRUE;
			playing->m_status = OAS_Stopping;
			return TRUE;
		}
		return startSample(playing);
	}
	return FALSE;
}

// MilesAudioManager::notifyOfAudioCompletion: the next portion or loop, else
// stopping.
void OpenALAudioManager::completed(OpenALPlayingAudio *playing)
{
	++m_stats.completions;
	AudioEventRTS *event = playing->m_audioEventRTS.Peek();
	if (playing->m_type != OAT_Stream)
	{
		if (event->getAudioEventInfo()->m_control & AC_LOOP)
		{
			if (event->getNextPlayPortion() == PP_Attack)
				event->setNextPlayPortion(PP_Sound);
			if (event->getNextPlayPortion() == PP_Sound)
			{
				event->decreaseLoopCount();
				if (startNextLoop(playing))
					return;
			}
		}
		event->advanceNextPlayPortion();
		if (event->getNextPlayPortion() != PP_Done)
		{
			closePortion(playing);
			if (startSample(playing))
				return;
		}
	}
	// Cleaned up by the next processPlayingList.
	if (playing->m_status == OAS_Playing)
		playing->m_status = OAS_Stopping;
}

void OpenALAudioManager::notifyOfAudioCompletion(UnsignedInt audioCompleted, UnsignedInt flags)
{
	PlayingList *list = flags == 0 ? &m_playingSounds : flags == 1 ? &m_playing3DSounds : &m_playingStreams;
	for (OpenALPlayingAudio *playing : *list)
	{
		if (playing->m_source == audioCompleted && playing->isPlaying())
		{
			completed(playing);
			return;
		}
	}
	DEBUG_LOG(("OpenALAudioManager: audio %u (kind %u) completed, but it is not playing", audioCompleted, flags));
}

// The sources' ends, found by asking OpenAL (Miles called back).
void OpenALAudioManager::pollSources()
{
	if (m_context == nullptr)
		return;
	for (PlayingList *list : { &m_playingSounds, &m_playing3DSounds })
	{
		for (OpenALPlayingAudio *playing : *list)
		{
			if (!playing->isPlaying() || playing->m_paused || playing->m_source == 0)
				continue;
			ALint state = 0;
			alGetSourcei(playing->m_source, AL_SOURCE_STATE, &state);
			if (state == AL_STOPPED)
				completed(playing);
		}
	}
	for (PlayingList *list : { &m_playingStreams, &m_fadingAudio })
		for (OpenALPlayingAudio *playing : *list)
			if (playing->isPlaying() && !playing->m_paused && playing->m_type == OAT_Stream)
				serviceStream(playing);
	checkError("pollSources");
}

//-------------------------------------------------------------------------------------------------
AsciiString OpenALAudioManager::nextMusicTrack()
{
	AsciiString trackName;
	if (OpenALPlayingAudio *playing = findActiveMusic())
		trackName = playing->m_audioEventRTS->getEventName();
	removeAudioEvent(AHSV_StopTheMusic);
	trackName = nextTrackName(trackName);
	AudioEventRTS newTrack(trackName);
	addAudioEvent(&newTrack);
	return trackName;
}

AsciiString OpenALAudioManager::prevMusicTrack()
{
	AsciiString trackName;
	if (OpenALPlayingAudio *playing = findActiveMusic())
		trackName = playing->m_audioEventRTS->getEventName();
	removeAudioEvent(AHSV_StopTheMusic);
	trackName = prevTrackName(trackName);
	AudioEventRTS newTrack(trackName);
	addAudioEvent(&newTrack);
	return trackName;
}

Bool OpenALAudioManager::isMusicPlaying() const
{
	return findActiveMusic() != nullptr;
}

// MilesAudioManager::hasMusicTrackCompleted: the track has played through at least NUMBEROFTIMES.
Bool OpenALAudioManager::hasMusicTrackCompleted(const AsciiString &trackName, Int numberOfTimes) const
{
	if (const OpenALPlayingAudio *playing = findActiveMusic(&trackName))
	{
		if (playing->m_stream)
		{
			std::lock_guard<std::mutex> lock(m_pump->m_lock);
			if (playing->m_stream->m_loops >= numberOfTimes)
				return TRUE;
		}
	}
	return FALSE;
}

// MilesAudioManager::isCurrentlyPlaying: playing, about to be played again, or requested.
Bool OpenALAudioManager::isCurrentlyPlaying(AudioHandle handle)
{
	for (const PlayingList *list : { &m_playingSounds, &m_playing3DSounds, &m_playingStreams })
		for (OpenALPlayingAudio *playing : *list)
			if (playing->isPlayingOrRequested() && playing->m_audioEventRTS->getPlayingHandle() == handle)
				return TRUE;
	for (AudioRequest *req : m_audioRequests)
		if (req->m_pendingEvent && req->m_pendingEvent->getPlayingHandle() == handle)
			return TRUE;
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
void OpenALAudioManager::enumerateDevices()
{
	m_devices.clear();
	const ALCenum which = alcIsExtensionPresent(nullptr, "ALC_ENUMERATE_ALL_EXT") ? ALC_ALL_DEVICES_SPECIFIER : ALC_DEVICE_SPECIFIER;
	// A list of names, each terminated, the list by an empty name.
	const ALCchar *list = alcGetString(nullptr, which);
	while (list && *list)
	{
		m_devices.push_back(AsciiString(list));
		list += strlen(list) + 1;
	}
}

UnsignedInt OpenALAudioManager::getProviderCount() const
{
	return (UnsignedInt)m_devices.size();
}

AsciiString OpenALAudioManager::getProviderName(UnsignedInt providerNum) const
{
	return providerNum < m_devices.size() ? m_devices[providerNum] : AsciiString::TheEmptyString;
}

UnsignedInt OpenALAudioManager::getProviderIndex(AsciiString providerName) const
{
	for (size_t i = 0; i < m_devices.size(); ++i)
		if (m_devices[i] == providerName)
			return (UnsignedInt)i;
	return PROVIDER_ERROR;
}

void OpenALAudioManager::selectProvider(UnsignedInt providerNdx)
{
	if (providerNdx == m_selectedProvider && m_device)
		return;
	closeDevice();
	m_selectedProvider = providerNdx;
	openDevice();
}

void OpenALAudioManager::unselectProvider()
{
	closeDevice();
	m_selectedProvider = PROVIDER_ERROR;
}

// The pools of 2D and 3D sources (MilesAudioManager::initSamplePools).
void OpenALAudioManager::createSources()
{
	const Int counts[2] = { m_audioSettings->m_sampleCount2D, m_audioSettings->m_sampleCount3D };
	for (Int kind = 0; kind < 2; ++kind)
	{
		std::vector<UnsignedInt> &all = kind == 0 ? m_sources2D : m_sources3D;
		std::vector<UnsignedInt> &available = kind == 0 ? m_available2D : m_available3D;
		for (Int i = 0; i < counts[kind]; ++i)
		{
			checkError("createSources");
			ALuint source = 0;
			alGenSources(1, &source);
			if (alGetError() != AL_NO_ERROR)
			{
				DEBUG_LOG(("OpenALAudioManager: only %d of %d %s sources", i, counts[kind], kind == 0 ? "2D" : "3D"));
				break;
			}
			if (kind == 0)
			{
				// At the listener: centred, no distance attenuation (Miles' pan 0.5).
				alSourcei(source, AL_SOURCE_RELATIVE, AL_TRUE);
				alSource3f(source, AL_POSITION, 0.0f, 0.0f, 0.0f);
				alSourcef(source, AL_ROLLOFF_FACTOR, 0.0f);
			}
			else
			{
				alSourcei(source, AL_SOURCE_RELATIVE, AL_FALSE);
				alSourcef(source, AL_ROLLOFF_FACTOR, 1.0f);
			}
			all.push_back(source);
		}
		available = all;
	}
	m_numStreams = m_audioSettings->m_streamCount;
}

void OpenALAudioManager::destroySources()
{
	for (std::vector<UnsignedInt> *pool : { &m_sources2D, &m_sources3D })
	{
		if (!pool->empty() && m_context)
			alDeleteSources(ALsizei(pool->size()), pool->data());
		pool->clear();
	}
	m_available2D.clear();
	m_available3D.clear();
	m_numStreams = 0;
}

// MilesAudioManager::openDevice: the device (the selected provider, the
// preferred one, else OpenAL's default), its context and the source pools.
void OpenALAudioManager::openDevice()
{
	if (m_device)
		return;
	// -noaudio: no device.
	if (TheGlobalData && !TheGlobalData->m_audioOn)
		return;
	enumerateDevices();
	if (m_selectedProvider >= m_devices.size() && m_preferredProvider.isNotEmpty())
		m_selectedProvider = getProviderIndex(m_preferredProvider);

	m_loopback = FALSE;
	if (m_loopbackRate > 0)
	{
		if (alcIsExtensionPresent(nullptr, "ALC_SOFT_loopback"))
		{
			s_alcLoopbackOpenDevice = reinterpret_cast<LPALCLOOPBACKOPENDEVICESOFT>(alcGetProcAddress(nullptr, "alcLoopbackOpenDeviceSOFT"));
			s_alcIsRenderFormatSupported = reinterpret_cast<LPALCISRENDERFORMATSUPPORTEDSOFT>(alcGetProcAddress(nullptr, "alcIsRenderFormatSupportedSOFT"));
			s_alcRenderSamples = reinterpret_cast<LPALCRENDERSAMPLESSOFT>(alcGetProcAddress(nullptr, "alcRenderSamplesSOFT"));
		}
		if (s_alcLoopbackOpenDevice && s_alcRenderSamples && s_alcIsRenderFormatSupported)
		{
			m_device = s_alcLoopbackOpenDevice(nullptr);
			if (m_device && !s_alcIsRenderFormatSupported(m_device, m_loopbackRate, ALC_STEREO_SOFT, ALC_SHORT_SOFT))
			{
				alcCloseDevice(m_device);
				m_device = nullptr;
			}
		}
		if (m_device == nullptr)
		{
			DEBUG_LOG(("OpenALAudioManager::openDevice - no loopback device"));
			return;
		}
		m_loopback = TRUE;
		const ALCint attributes[] = { ALC_FORMAT_CHANNELS_SOFT, ALC_STEREO_SOFT, ALC_FORMAT_TYPE_SOFT, ALC_SHORT_SOFT,
			ALC_FREQUENCY, m_loopbackRate, ALC_HRTF_SOFT, ALC_FALSE, 0 };
		m_context = alcCreateContext(m_device, attributes);
	}
	else
	{
		const char *name = m_selectedProvider < m_devices.size() ? m_devices[m_selectedProvider].str() : nullptr;
		m_device = alcOpenDevice(name);
		if (m_device == nullptr && name != nullptr)
			m_device = alcOpenDevice(nullptr);
		if (m_device == nullptr)
		{
			// As Miles: without a device the audio turns off, silently.
			DEBUG_LOG(("OpenALAudioManager::openDevice - no OpenAL device"));
			setOn(FALSE, AudioAffect_All);
			return;
		}
		m_context = alcCreateContext(m_device, nullptr);
	}
	if (m_context == nullptr || !alcMakeContextCurrent(m_context))
	{
		DEBUG_LOG(("OpenALAudioManager::openDevice - no OpenAL context"));
		closeDevice();
		return;
	}
	alGetError();
	if (!m_loopback)
	{
		const UnsignedInt opened = getProviderIndex(getOpenedDeviceName());
		if (opened != PROVIDER_ERROR)
			m_selectedProvider = opened;
	}

	// The 3D rolloff: full volume up to the minimum distance, then halved with
	// each doubling, no further attenuation beyond the maximum (the inverse
	// distance law Miles' 3D providers document; their output was not compared).
	alDistanceModel(AL_INVERSE_DISTANCE_CLAMPED);

	m_efx = FALSE;
	if (alcIsExtensionPresent(m_device, "ALC_EXT_EFX"))
	{
		s_alGenFilters = reinterpret_cast<LPALGENFILTERS>(alGetProcAddress("alGenFilters"));
		s_alDeleteFilters = reinterpret_cast<LPALDELETEFILTERS>(alGetProcAddress("alDeleteFilters"));
		s_alFilteri = reinterpret_cast<LPALFILTERI>(alGetProcAddress("alFilteri"));
		s_alFilterf = reinterpret_cast<LPALFILTERF>(alGetProcAddress("alFilterf"));
		if (s_alGenFilters && s_alDeleteFilters && s_alFilteri && s_alFilterf)
		{
			ALuint filter = 0;
			s_alGenFilters(1, &filter);
			s_alFilteri(filter, AL_FILTER_TYPE, AL_FILTER_LOWPASS);
			if (alGetError() == AL_NO_ERROR)
			{
				m_lowPassFilter = filter;
				m_efx = TRUE;
			}
		}
	}

	if (m_preferredSpeaker.isNotEmpty())
		m_speakerType = translateSpeakerTypeToUnsignedInt(m_preferredSpeaker);
	createSources();
	setDeviceListenerPosition();
	refreshCachedVariables();
	m_pump->start();
	checkError("openDevice");
	// Movies may take this device's channels now (Miles' selectProvider).
	if (TheVideoPlayer)
		TheVideoPlayer->notifyVideoPlayerOfNewProvider(TRUE);
}

void OpenALAudioManager::closeDevice()
{
	if (m_device == nullptr)
		return;
	if (m_context)
	{
		// The movies' sound goes with the device (Miles' unselectProvider: the
		// video player gives up its handle first).
		if (TheVideoPlayer)
			TheVideoPlayer->notifyVideoPlayerOfNewProvider(FALSE);
		reapMovieChannels(TRUE);
		stopAllAudioImmediately();
		m_pump->stop();
		clearCache();
		destroySources();
		if (m_efx && m_lowPassFilter)
			s_alDeleteFilters(1, &m_lowPassFilter);
		m_lowPassFilter = 0;
		m_efx = FALSE;
		if (alcGetCurrentContext() == m_context)
			alcMakeContextCurrent(nullptr);
		alcDestroyContext(m_context);
		m_context = nullptr;
	}
	alcCloseDevice(m_device);
	m_device = nullptr;
	m_loopback = FALSE;
}

AsciiString OpenALAudioManager::getOpenedDeviceName() const
{
	if (m_device == nullptr)
		return AsciiString::TheEmptyString;
	const ALCchar *name = alcIsExtensionPresent(m_device, "ALC_ENUMERATE_ALL_EXT")
		? alcGetString(m_device, ALC_ALL_DEVICES_SPECIFIER) : alcGetString(m_device, ALC_DEVICE_SPECIFIER);
	return AsciiString(name ? name : "");
}

Bool OpenALAudioManager::renderLoopback(Short *out, Int frames)
{
	if (!m_loopback || m_device == nullptr || frames <= 0)
		return FALSE;
	s_alcRenderSamples(m_device, out, frames);
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
// MilesAudioManager::doesViolateLimit.
Bool OpenALAudioManager::doesViolateLimit(AudioEventRTS *event) const
{
	const Int limit = event->getAudioEventInfo()->m_limit;
	if (limit == 0)
		return FALSE;
	Int totalCount = 0;
	Int totalRequestCount = 0;
	const PlayingList &list = event->isPositionalAudio() ? m_playing3DSounds : m_playingSounds;
	for (OpenALPlayingAudio *playing : list)
	{
		if (!playing->isPlayingOrRequested())
			continue;
		if (playing->m_audioEventRTS->getEventName() == event->getEventName())
		{
			if (totalCount == 0)
				event->setHandleToKill(playing->m_audioEventRTS->getPlayingHandle());	// the oldest of its kind
			++totalCount;
		}
	}
	for (AudioRequest *req : m_audioRequests)
	{
		if (req->m_pendingEvent && req->m_pendingEvent->getEventName() == event->getEventName())
		{
			++totalRequestCount;
			++totalCount;
		}
	}
	// An interrupting sound replaces the oldest one, unless the requests of this
	// frame already reach the limit.
	if (event->getAudioEventInfo()->m_control & AC_INTERRUPT)
	{
		if (totalRequestCount < limit)
		{
			const Int totalPlayingCount = totalCount - totalRequestCount;
			if (totalRequestCount + totalPlayingCount < limit)
				event->setHandleToKill(0);
			return FALSE;
		}
	}
	if (totalCount < limit)
	{
		event->setHandleToKill(0);
		return FALSE;
	}
	return TRUE;
}

Bool OpenALAudioManager::isPlayingAlready(AudioEventRTS *event) const
{
	const PlayingList &list = event->isPositionalAudio() ? m_playing3DSounds : m_playingSounds;
	for (OpenALPlayingAudio *playing : list)
		if (playing->isPlaying() && playing->m_audioEventRTS->getEventName() == event->getEventName())
			return TRUE;
	return FALSE;
}

Bool OpenALAudioManager::isObjectPlayingVoice(UnsignedInt objID) const
{
	if (objID == 0)
		return FALSE;
	for (const PlayingList *list : { &m_playingSounds, &m_playing3DSounds })
		for (OpenALPlayingAudio *playing : *list)
			if (playing->isPlaying() && playing->m_audioEventRTS->getObjectID() == objID
				&& (playing->m_audioEventRTS->getAudioEventInfo()->m_type & ST_VOICE))
				return TRUE;
	return FALSE;
}

AudioEventRTS *OpenALAudioManager::findLowestPrioritySound(AudioEventRTS *event) const
{
	const AudioPriority priority = event->getAudioEventInfo()->m_priority;
	if (priority == AP_LOWEST)
		return nullptr;
	AudioEventRTS *lowestPriorityEvent = nullptr;
	AudioPriority lowestPriority = priority;
	const PlayingList &list = event->isPositionalAudio() ? m_playing3DSounds : m_playingSounds;
	for (OpenALPlayingAudio *playing : list)
	{
		if (!playing->isPlaying())
			continue;
		AudioEventRTS *itEvent = playing->m_audioEventRTS.Peek();
		const AudioPriority itPriority = itEvent->getAudioEventInfo()->m_priority;
		if (itPriority < lowestPriority)
		{
			lowestPriorityEvent = itEvent;
			lowestPriority = itPriority;
			if (lowestPriority == AP_LOWEST)
				return lowestPriorityEvent;
		}
	}
	return lowestPriorityEvent;
}

Bool OpenALAudioManager::isPlayingLowerPriority(AudioEventRTS *event) const
{
	const AudioPriority priority = event->getAudioEventInfo()->m_priority;
	if (priority == AP_LOWEST)
		return FALSE;
	const PlayingList &list = event->isPositionalAudio() ? m_playing3DSounds : m_playingSounds;
	for (OpenALPlayingAudio *playing : list)
		if (playing->isPlaying() && playing->m_audioEventRTS->getAudioEventInfo()->m_priority < priority)
			return TRUE;
	return FALSE;
}

Bool OpenALAudioManager::killLowestPrioritySoundImmediately(AudioEventRTS *event)
{
	AudioEventRTS *lowest = findLowestPrioritySound(event);
	if (lowest == nullptr)
		return FALSE;
	PlayingList &list = event->isPositionalAudio() ? m_playing3DSounds : m_playingSounds;
	for (OpenALPlayingAudio *playing : list)
	{
		if (playing->isPlaying() && playing->m_audioEventRTS.Peek() == lowest)
		{
			stopPlayingAudio(playing);
			return TRUE;
		}
	}
	return FALSE;
}

void OpenALAudioManager::adjustVolumeOfPlayingAudio(AsciiString eventName, Real newVolume)
{
	for (PlayingList *list : { &m_playingSounds, &m_playing3DSounds, &m_playingStreams })
	{
		for (OpenALPlayingAudio *playing : *list)
		{
			if (!playing->isPlaying() || playing->m_audioEventRTS->getEventName() != eventName)
				continue;
			playing->m_audioEventRTS->setVolume(newVolume);
			adjustPlayingVolume(playing);
		}
	}
}

void OpenALAudioManager::removePlayingAudio(AsciiString eventName)
{
	for (PlayingList *list : { &m_playingSounds, &m_playing3DSounds, &m_playingStreams })
		for (OpenALPlayingAudio *playing : *list)
			if (playing->m_audioEventRTS->getEventName() == eventName)
				stopPlayingAudio(playing);
}

void OpenALAudioManager::removeAllDisabledAudio()
{
	for (PlayingList *list : { &m_playingSounds, &m_playing3DSounds, &m_playingStreams })
		for (OpenALPlayingAudio *playing : *list)
			if (playing->m_audioEventRTS->getVolume() == 0.0f)
				stopPlayingAudio(playing);
}

//-------------------------------------------------------------------------------------------------
// MilesAudioManager::processRequestList.
void OpenALAudioManager::processRequestList()
{
	for (std::list<AudioRequest *>::iterator it = m_audioRequests.begin(); it != m_audioRequests.end(); )
	{
		AudioRequest *req = *it;
		if (!shouldProcessRequestThisFrame(req))
		{
			adjustRequest(req);
			++it;
			continue;
		}
		if (!req->m_requiresCheckForSample || checkForSample(req))
			processRequest(req);
		deleteInstance(req);
		it = m_audioRequests.erase(it);
	}
}

void OpenALAudioManager::processRequest(AudioRequest *req)
{
	switch (req->m_request)
	{
		case AR_Play:
			// Without a device the request is released (as AudioManagerDummy).
			if (m_context)
				playAudioEvent(req);
			break;
		case AR_Pause:
			break;	// as MilesAudioManager::pauseAudioEvent: nothing
		case AR_Stop:
			stopAudioEvent(req->m_handleToInteractOn);
			break;
	}
}

Bool OpenALAudioManager::shouldProcessRequestThisFrame(AudioRequest *req) const
{
	if (req->m_pendingEvent == nullptr)
		return TRUE;
	return req->m_pendingEvent->getDelay() < MSEC_PER_LOGICFRAME_REAL;
}

void OpenALAudioManager::adjustRequest(AudioRequest *req)
{
	if (req->m_pendingEvent == nullptr)
		return;
	req->m_pendingEvent->decrementDelay(MSEC_PER_LOGICFRAME_REAL);
	req->m_requiresCheckForSample = true;
}

Bool OpenALAudioManager::checkForSample(AudioRequest *req)
{
	if (req->m_pendingEvent == nullptr)
		return TRUE;
	if (req->m_pendingEvent->getAudioEventInfo() == nullptr)
		getInfoForAudioEvent(req->m_pendingEvent.Peek());
	if (req->m_pendingEvent->getAudioEventInfo()->m_type != AT_SoundEffect)
		return TRUE;
	return m_sound->canPlayNow(req->m_pendingEvent.Peek());
}

// MilesAudioManager::processPlayingList.
void OpenALAudioManager::processPlayingList()
{
	for (PlayingList *list : { &m_playingSounds, &m_playing3DSounds, &m_playingStreams })
	{
		for (OpenALPlayingAudio *playing : *list)
		{
			if (playing->m_status == OAS_Stopping)
			{
				if (playing->m_rerequestOnNextUpdate)
				{
					rerequestPlayingAudio(playing);
					playing->m_rerequestOnNextUpdate = FALSE;
				}
				stopPlayingAudio(playing);
				continue;
			}
			if (playing->m_status == OAS_Stopped)
				continue;
			if (m_volumeHasChanged)
				adjustPlayingVolume(playing);
			if (list != &m_playing3DSounds)
				continue;

			// 3D: follow the event's position; stop it when its owner is gone or it is too quiet.
			AudioEventRTS *event = playing->m_audioEventRTS.Peek();
			const Coord3D *pos = event->isPositionalAudio() ? event->getCurrentPosition() : nullptr;
			if (pos == nullptr)
			{
				stopPlayingAudio(playing);
				continue;
			}
			if (event->isDead())
			{
				stopAudioEvent(event->getPlayingHandle());
				continue;
			}
			// (Miles divides by the 2D sound volume here; a zero divisor kept the sound.)
			const Real divisor = m_sound3DVolume > 0.0f ? m_soundVolume : 1.0f;
			const Real effectiveVolume = getEffectiveVolume(event);
			const Real volForConsideration = divisor != 0.0f ? effectiveVolume / divisor : m_audioSettings->m_minVolume;
			const Bool playAnyways = BitIsSet(event->getAudioEventInfo()->m_type, ST_GLOBAL)
				|| event->getAudioEventInfo()->m_priority == AP_CRITICAL;
			if (volForConsideration < m_audioSettings->m_minVolume && !playAnyways)
				stopPlayingAudio(playing);
			else if (playing->m_source)
			{
				alSource3f(playing->m_source, AL_POSITION, pos->x, pos->y, pos->z);
				// The range's fade every frame, not only when the sound starts (upstream's #3511).
				applyVolume(playing, effectiveVolume);
			}
		}
	}

	releaseStoppedIn(m_playingSounds);
	releaseStoppedIn(m_playing3DSounds);
	releaseStoppedIn(m_playingStreams);

	// Streams asked to fade move to the fade list.
	for (PlayingList::iterator it = m_playingStreams.begin(); it != m_playingStreams.end(); )
	{
		if ((*it)->m_fade)
		{
			m_fadingAudio.push_back(*it);
			it = m_playingStreams.erase(it);
		}
		else
			++it;
	}

	if (m_volumeHasChanged)
	{
		m_volumeHasChanged = false;
		// Movie audio does not go through this mixer.
		if (TheVideoPlayer)
			TheVideoPlayer->setVolume(getVolume(AudioAffect_Speech));
	}
	checkError("processPlayingList");
}

// MilesAudioManager::processFadingList: FadeAudioFrames frames to silence, then stopped.
void OpenALAudioManager::processFadingList()
{
	const Int fadeFrames = m_audioSettings->m_fadeAudioFrames;
	for (OpenALPlayingAudio *playing : m_fadingAudio)
	{
		if (playing->m_framesFaded >= fadeFrames)
		{
			stopPlayingAudio(playing);
			continue;
		}
		if (playing->m_status == OAS_Stopped)
			continue;
		++playing->m_framesFaded;
		Real volume = getEffectiveVolume(playing->m_audioEventRTS.Peek());
		volume *= (1.0f - 1.0f * playing->m_framesFaded / fadeFrames);
		applyVolume(playing, volume);
	}
	releaseStoppedIn(m_fadingAudio);
}

//-------------------------------------------------------------------------------------------------
// MilesAudioManager::friend_forcePlayAudioEventRTS (mission briefings): played
// at once, on a source of its own, at the speech volume.
void OpenALAudioManager::friend_forcePlayAudioEventRTS(const AudioEventRTS *eventToPlay)
{
	if (m_context == nullptr)
		return;
	if (!eventToPlay->getAudioEventInfo())
	{
		getInfoForAudioEvent(eventToPlay);
		if (!eventToPlay->getAudioEventInfo())
		{
			DEBUG_CRASH(("No info for forced audio event '%s'", eventToPlay->getEventName().str()));
			return;
		}
	}
	switch (eventToPlay->getAudioEventInfo()->m_soundType)
	{
		case AT_Music:
			if (!isOn(AudioAffect_Music))
				return;
			break;
		case AT_SoundEffect:
			if (!isOn(AudioAffect_Sound) || !isOn(AudioAffect_Sound3D))
				return;
			break;
		case AT_Streaming:
			if (!isOn(AudioAffect_Speech))
				return;
			break;
		default:
			break;
	}
	AudioEventRTS event = *eventToPlay;
	event.generateFilename();
	event.generatePlayInfo();
	for (const std::pair<AsciiString, Real> &adjusted : m_adjustedVolumes)
	{
		if (adjusted.first == event.getEventName())
		{
			event.setVolume(adjusted.second);
			break;
		}
	}
	OpenALAudioDecoder *decoder = OpenALAudioDecoder::open(event.getFilename().str());
	std::vector<Short> samples;
	if (decoder == nullptr || !decoder->readAll(samples, FORCED_SOUND_MAX_BYTES) || samples.empty())
	{
		++m_stats.decodeFailures;
		delete decoder;
		return;
	}
	checkError("friend_forcePlayAudioEventRTS");
	ALuint buffer = 0, source = 0;
	alGenBuffers(1, &buffer);
	alBufferData(buffer, formatFor(decoder->getChannels()), samples.data(), ALsizei(samples.size() * sizeof(Short)), decoder->getRate());
	alGenSources(1, &source);
	if (alGetError() != AL_NO_ERROR)
	{
		++m_stats.alErrors;
		if (source)
			alDeleteSources(1, &source);
		alDeleteBuffers(1, &buffer);
		delete decoder;
		return;
	}
	delete decoder;
	alSourcei(source, AL_SOURCE_RELATIVE, AL_TRUE);
	alSourcef(source, AL_ROLLOFF_FACTOR, 0.0f);
	alSourcei(source, AL_BUFFER, ALint(buffer));
	alSourcef(source, AL_GAIN, event.getVolume() * getVolume(AudioAffect_Speech));
	alSourcePlay(source);
	m_forcePlayed.push_back(std::make_pair(UnsignedInt(source), UnsignedInt(buffer)));
	checkError("friend_forcePlayAudioEventRTS");
}

void OpenALAudioManager::releaseForcePlayed(Bool all)
{
	if (m_context == nullptr)
	{
		m_forcePlayed.clear();
		return;
	}
	for (size_t i = 0; i < m_forcePlayed.size(); )
	{
		ALuint source = m_forcePlayed[i].first, buffer = m_forcePlayed[i].second;
		ALint state = AL_STOPPED;
		if (!all)
			alGetSourcei(source, AL_SOURCE_STATE, &state);
		if (state == AL_STOPPED)
		{
			alSourceStop(source);
			alDeleteSources(1, &source);
			alDeleteBuffers(1, &buffer);
			m_forcePlayed.erase(m_forcePlayed.begin() + i);
		}
		else
			++i;
	}
}

//-------------------------------------------------------------------------------------------------
Real OpenALAudioManager::getFileLengthMS(AsciiString strToLoad) const
{
	if (strToLoad.isEmpty())
		return 0.0f;
	OpenALAudioDecoder *decoder = OpenALAudioDecoder::open(strToLoad.str());
	if (decoder == nullptr)
		return 0.0f;
	// Miles' whole milliseconds (AIL_stream_ms_position's total), not the decoded length.
	const Int length = decoder->getMilesLengthMS();
	delete decoder;
	return length > 0 ? INT_TO_REAL(length) : 0.0f;
}

// The samples playing FILETOCLOSE stop at once (the cache is freeing it).
void OpenALAudioManager::closeAnySamplesUsingFile(const void *fileToClose)
{
	for (PlayingList *list : { &m_playingSounds, &m_playing3DSounds, &m_fadingAudio })
	{
		for (OpenALPlayingAudio *playing : *list)
		{
			if (playing->m_file == fileToClose)
			{
				stopPlayingAudio(playing);
				playing->m_file = nullptr;	// the cache entry goes; it is not closed again
			}
		}
	}
}

//-------------------------------------------------------------------------------------------------
// AudioFileCache::openFile: the event's current portion, decoded into a buffer once.
OpenALCachedSample *OpenALAudioManager::openSample(AudioEventRTS *event)
{
	AsciiString name;
	switch (event->getNextPlayPortion())
	{
		case PP_Attack:
			name = event->getAttackFilename();
			break;
		case PP_Sound:
			name = event->getFilename();
			break;
		case PP_Decay:
			name = event->getDecayFilename();
			break;
		case PP_Done:
		default:
			return nullptr;
	}
	for (OpenALCachedSample *cached : m_cache)
	{
		if (cached->m_name == name)
		{
			if (event->isPositionalAudio() && cached->m_channels > 1)
			{
				++m_stats.stereoPositionalRefused;
				return nullptr;
			}
			++cached->m_openCount;
			return cached;
		}
	}
	if (name.isEmpty())
		return nullptr;

	const char *why = nullptr;
	OpenALAudioDecoder *decoder = OpenALAudioDecoder::open(name.str(), &why);
	if (decoder == nullptr)
	{
		++m_stats.decodeFailures;
		DEBUG_LOG(("OpenALAudioManager: cannot open the sound '%s': %s", name.str(), why ? why : "?"));
		return nullptr;
	}
	// Miles refused stereo files as 3D sounds (a DEBUG_CRASH, then nothing played).
	if (event->isPositionalAudio() && decoder->getChannels() > 1)
	{
		++m_stats.stereoPositionalRefused;
		DEBUG_LOG(("OpenALAudioManager: '%s' is stereo, asked for as a positional sound", name.str()));
		delete decoder;
		return nullptr;
	}
	// The decoded size, known before decoding (WAVE: from its chunks; MP3: a
	// scan of its frame headers): a file larger than the whole footprint is
	// refused without being decoded (Miles' cache refused it too).
	const Int channels = decoder->getChannels();
	const Int rate = decoder->getRate();
	const Int64 footprint = Int64(m_audioSettings->m_maxCacheSize);
	const Int totalFrames = decoder->getTotalFrames();
	const Int64 expectedBytes = Int64(totalFrames) * channels * Int64(sizeof(Short));
	if (totalFrames < 0 || expectedBytes > footprint)
	{
		++m_stats.cacheRefusals;
		DEBUG_LOG(("OpenALAudioManager: '%s' (%lld bytes decoded) does not fit in the cache", name.str(), (long long)expectedBytes));
		delete decoder;
		return nullptr;
	}
	std::vector<Short> samples;
	samples.reserve(size_t(expectedBytes / Int64(sizeof(Short))));
	// (An MP3 may decode slightly more than its scan said: bounded by the footprint all the same.)
	const Bool decoded = decoder->readAll(samples, footprint);
	delete decoder;
	m_stats.bytesDecoded += UnsignedInt64(samples.size() * sizeof(Short));
	if (!decoded || samples.empty() || Int64(samples.size() * sizeof(Short)) > footprint)
	{
		++m_stats.decodeFailures;
		DEBUG_LOG(("OpenALAudioManager: cannot decode the sound '%s'", name.str()));
		return nullptr;
	}

	OpenALCachedSample *sample = NEW OpenALCachedSample;
	sample->m_name = name;
	sample->m_buffer = 0;
	sample->m_bytes = UnsignedInt(samples.size() * sizeof(Short));	// at most the footprint (an UnsignedInt)
	sample->m_openCount = 1;
	sample->m_channels = channels;
	sample->m_priority = event->getAudioEventInfo()->m_priority;

	if (m_cacheBytes + sample->m_bytes > m_audioSettings->m_maxCacheSize)
	{
		const UnsignedInt needed = m_cacheBytes + sample->m_bytes - m_audioSettings->m_maxCacheSize;
		if (!freeCacheSpace(needed, *sample))
		{
			++m_stats.cacheRefusals;
			delete sample;
			return nullptr;
		}
	}
	// Errors left from before are counted, not discarded.
	checkError("openSample");
	alGenBuffers(1, &sample->m_buffer);
	alBufferData(sample->m_buffer, formatFor(channels), samples.data(), ALsizei(sample->m_bytes), rate);
	if (alGetError() != AL_NO_ERROR)
	{
		++m_stats.alErrors;
		alDeleteBuffers(1, &sample->m_buffer);
		delete sample;
		return nullptr;
	}
	m_cacheBytes += sample->m_bytes;
	m_cache.push_back(sample);
	++m_stats.filesDecoded;
	return sample;
}

// AudioFileCache::closeFile: one user less (the file stays cached).
void OpenALAudioManager::closeSample(OpenALCachedSample *sample)
{
	if (sample == nullptr)
		return;
	for (OpenALCachedSample *cached : m_cache)
	{
		if (cached == sample)
		{
			if (cached->m_openCount > 0)
				--cached->m_openCount;
			return;
		}
	}
}

// AudioFileCache::freeEnoughSpaceForSample's rules: unused files first, then
// those in use of lower priority than FORSAMPLE's, until NEEDED bytes are
// free; nothing is freed if that is not enough. Within each kind the oldest
// go first (Miles walks its hash map: another order).
Bool OpenALAudioManager::freeCacheSpace(UnsignedInt needed, const OpenALCachedSample &forSample)
{
	std::vector<OpenALCachedSample *> toFree;
	UnsignedInt total = 0;
	for (OpenALCachedSample *cached : m_cache)
	{
		if (cached->m_openCount == 0)
		{
			toFree.push_back(cached);
			total += cached->m_bytes;
			if (total >= needed)
				break;
		}
	}
	if (total < needed)
	{
		for (OpenALCachedSample *cached : m_cache)
		{
			if (cached->m_openCount > 0 && cached->m_priority < forSample.m_priority)
			{
				toFree.push_back(cached);
				total += cached->m_bytes;
				if (total >= needed)
					break;
			}
		}
	}
	if (total < needed)
		return FALSE;
	for (OpenALCachedSample *cached : toFree)
	{
		m_cache.remove(cached);
		m_cacheBytes -= cached->m_bytes;
		releaseCachedSample(cached);
		++m_stats.cacheEvictions;
	}
	return TRUE;
}

// AudioFileCache::releaseOpenAudioFile.
void OpenALAudioManager::releaseCachedSample(OpenALCachedSample *sample)
{
	if (sample->m_openCount > 0)
		closeAnySamplesUsingFile(sample);
	if (sample->m_buffer && m_context)
	{
		alDeleteBuffers(1, &sample->m_buffer);
		checkError("releaseCachedSample");
	}
	delete sample;
}

void OpenALAudioManager::clearCache()
{
	for (OpenALCachedSample *cached : m_cache)
	{
		DEBUG_ASSERTLOG(cached->m_openCount == 0, ("Sample '%s' is still playing as the cache is cleared", cached->m_name.str()));
		releaseCachedSample(cached);
	}
	m_cache.clear();
	m_cacheBytes = 0;
}

//-------------------------------------------------------------------------------------------------
Bool OpenALAudioManager::shouldPlayLocally(const AudioEventRTS *audioEvent)
{
	if (ThePlayerList != nullptr)
		return AudioManager::shouldPlayLocally(audioEvent);
	const AudioEventInfo *ei = audioEvent->getAudioEventInfo();
	return ei->m_soundType == AT_Music || BitIsSet(ei->m_type, ST_EVERYONE);
}

// MilesAudioManager::setDeviceListenerPosition. Miles' (DirectSound's) space is
// left-handed and the game passed "up" as -z; OpenAL's is right-handed, so up
// is +z: in both, a sound at +x is on the right when facing +y.
void OpenALAudioManager::setDeviceListenerPosition()
{
	if (m_context == nullptr)
		return;
	alListener3f(AL_POSITION, m_listenerPosition.x, m_listenerPosition.y, m_listenerPosition.z);
	const ALfloat orientation[6] = { m_listenerOrientation.x, m_listenerOrientation.y, m_listenerOrientation.z, 0.0f, 0.0f, 1.0f };
	alListenerfv(AL_ORIENTATION, orientation);
}

//-------------------------------------------------------------------------------------------------
UnsignedInt OpenALAudioManager::getSourceOfHandle(AudioHandle handle) const
{
	const OpenALPlayingAudio *playing = findPlaying(handle);
	return playing ? playing->m_source : 0;
}

Int OpenALAudioManager::getSourceState(AudioHandle handle) const
{
	const OpenALPlayingAudio *playing = findPlaying(handle);
	if (playing == nullptr || playing->m_source == 0 || m_context == nullptr)
		return 0;
	ALint state = 0;
	alGetSourcei(playing->m_source, AL_SOURCE_STATE, &state);
	return state;
}

Real OpenALAudioManager::getSourceGain(AudioHandle handle) const
{
	const OpenALPlayingAudio *playing = findPlaying(handle);
	return playing ? playing->m_gain : -1.0f;
}
