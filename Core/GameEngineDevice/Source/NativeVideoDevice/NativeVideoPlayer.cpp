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

// NativeVideoPlayer.h's player (batch 42): BinkVideoPlayer.cpp's open and
// volume rules over MoviePlayback. Compiled like the engine (the platform
// layer's devices, PlatformDevices.cmake); the engine's main thread only.

#include "Precompiled/PreRTSPortable.h"

#include "NativeVideoDevice/NativeVideoPlayer.h"

#include "Common/AudioAffect.h"
#include "Common/FileSystem.h"
#include "Common/GameAudio.h"
#include "Common/GameMemory.h"
#include "Common/GlobalData.h"
#include "Common/Registry.h"
#include "Common/file.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{

// BinkVideoPlayer.cpp's names.
#define VIDEO_LANG_PATH_FORMAT "Data/%s/Movies/%s.%s"
#define VIDEO_PATH "Data\\Movies"
#define VIDEO_EXT "bik"

const Int kMaxMovieBytes = 256 * 1024 * 1024;	///< larger files are refused (the retail movies: 24 MB at most)
const size_t kHistory = 256;

NativeVideoStream::FrameObserver s_frameObserver = nullptr;
void *s_frameObserverContext = nullptr;

std::vector<NativeVideoRecord> &records()
{
	static std::vector<NativeVideoRecord> r;
	return r;
}

bool logging()
{
	const char *v = std::getenv("RTS_NATIVE_VIDEO_LOG");
	return v && *v && std::strcmp(v, "0") != 0;
}

void remember(const NativeVideoRecord &record)
{
	try
	{
		std::vector<NativeVideoRecord> &r = records();
		if (r.size() >= kHistory)
			r.erase(r.begin());
		r.push_back(record);
	}
	catch (...)
	{
		// (Diagnostics only.)
	}
}

rtsmovie::PixelFormat pixelFormat(VideoBuffer::Type type, bool &ok)
{
	ok = true;
	switch (type)
	{
	case VideoBuffer::TYPE_X8R8G8B8: return rtsmovie::PixelFormat::X8R8G8B8;
	case VideoBuffer::TYPE_R8G8B8: return rtsmovie::PixelFormat::R8G8B8;
	case VideoBuffer::TYPE_R5G6B5: return rtsmovie::PixelFormat::R5G6B5;
	case VideoBuffer::TYPE_X1R5G5B5: return rtsmovie::PixelFormat::X1R5G5B5;
	default: break;
	}
	ok = false;
	return rtsmovie::PixelFormat::X8R8G8B8;
}

} // namespace

//-------------------------------------------------------------------------------------------------

NativeVideoStream::NativeVideoStream(std::unique_ptr<rtsmovie::Playback> playback, const AsciiString &title, const std::string &path) :
	m_playback(std::move(playback)), m_title(title), m_path(path), m_renders(0), m_renderFailures(0)
{
}

NativeVideoStream::~NativeVideoStream()
{
	if (NativeVideoPlayer *player = dynamic_cast<NativeVideoPlayer *>(m_player))
		player->streamClosed(this);
	// (VideoStream's destructor unlinks the stream; the playback's joins its decoder thread.)
}

void NativeVideoStream::update()
{
	// BinkWait's service: nothing (the decoder runs on its own thread).
}

Bool NativeVideoStream::isFrameReady()
{
	return m_playback->isFrameReady();
}

void NativeVideoStream::frameDecompress()
{
	m_playback->frameDecompress();
}

void NativeVideoStream::frameRender(VideoBuffer *buffer)
{
	// BinkCopyToBuffer: the frame at the buffer's offset, unscaled, inside
	// the locked texture (its full size: the buffer's surface).
	if (buffer == nullptr)
		return;
	bool ok = false;
	const rtsmovie::PixelFormat format = pixelFormat(buffer->format(), ok);
	if (!ok)
		return;
	void *mem = buffer->lock();
	if (mem == nullptr)
		return;
	const Int maxW = Int(buffer->textureWidth()) - Int(buffer->xPos());
	const Int maxH = Int(buffer->textureHeight()) - Int(buffer->yPos());
	const bool drawn = m_playback->render(static_cast<uint8_t *>(mem), Int(buffer->pitch()), format, Int(buffer->xPos()), Int(buffer->yPos()),
		maxW, maxH);
	buffer->unlock();
	if (drawn)
		++m_renders;
	else
		++m_renderFailures;
}

void NativeVideoStream::frameNext()
{
	m_playback->frameNext();
	if (s_frameObserver)
		s_frameObserver(*this, m_playback->frameIndex(), s_frameObserverContext);
}

void NativeVideoStream::setFrameObserver(FrameObserver fn, void *context)
{
	s_frameObserver = fn;
	s_frameObserverContext = context;
}

Int NativeVideoStream::frameIndex()
{
	return m_playback->frameIndex();
}

Int NativeVideoStream::frameCount()
{
	return m_playback->frameCount();
}

void NativeVideoStream::frameGoto(Int index)
{
	m_playback->frameGoto(index);
}

Int NativeVideoStream::height()
{
	return m_playback->info().height;
}

Int NativeVideoStream::width()
{
	return m_playback->info().width;
}

//-------------------------------------------------------------------------------------------------

NativeVideoPlayer::NativeVideoPlayer() : m_audioValid(TRUE), m_volume(1.0f) {}

NativeVideoPlayer::~NativeVideoPlayer()
{
	deinit();
}

void NativeVideoPlayer::init()
{
	// Video.ini (VideoPlayer::init), then the sound handle's first use (BinkVideoPlayer's initializeBinkWithMiles).
	VideoPlayer::init();
	m_audioValid = TRUE;
	if (TheAudio)
		m_volume = TheAudio->getVolume(AudioAffect_Speech);
}

void NativeVideoPlayer::deinit()
{
	closeAllStreams();
	VideoPlayer::deinit();
}

void NativeVideoPlayer::reset()
{
	VideoPlayer::reset();
}

void NativeVideoPlayer::update()
{
	VideoPlayer::update();
}

void NativeVideoPlayer::loseFocus()
{
	VideoPlayer::loseFocus();
}

void NativeVideoPlayer::regainFocus()
{
	VideoPlayer::regainFocus();
}

Real NativeVideoPlayer::movieGain(Real speechVolume)
{
	// Never 0: Bink took 0 for full volume.
	const Int mod = (Int)((speechVolume * 0.8f) * 100) + 1;
	return Real((32768 * mod) / 100) / 32768.0f;
}

void NativeVideoPlayer::setVolume(Real volume)
{
	m_volume = volume;
	const Real gain = movieGain(volume);
	for (VideoStreamInterface *s = firstStream(); s != nullptr; s = s->next())
		static_cast<NativeVideoStream *>(s)->playback().setGain(gain);
}

void NativeVideoPlayer::notifyVideoPlayerOfNewProvider(Bool nowHasValid)
{
	// BinkVideoPlayer: the handle given back (BinkSetSoundTrack(0, 0)) or asked
	// for again. Natively the open movies lose their channel (their sound
	// stops, they go on by the wall clock); new ones get one again.
	m_audioValid = nowHasValid;
	if (!nowHasValid)
	{
		for (VideoStreamInterface *s = firstStream(); s != nullptr; s = s->next())
			static_cast<NativeVideoStream *>(s)->playback().attachAudio(nullptr);
	}
}

VideoStreamInterface *NativeVideoPlayer::openFile(const AsciiString &title, const char *path, Bool *found)
{
	*found = FALSE;
	File *file = TheFileSystem ? TheFileSystem->openFile(path, File::READ | File::BINARY | File::STREAMING) : nullptr;
	if (file == nullptr)
		return nullptr;
	*found = TRUE;
	NativeVideoRecord record;
	record.title = title.str();
	record.path = path;
	std::vector<uint8_t> bytes;
	std::string why;
	const Int size = file->size();
	bool read = false;
	if (size <= 0 || size > kMaxMovieBytes)
		why = "the file's size is out of range";
	else
	{
		try
		{
			bytes.resize(size_t(size));
			Int got = 0;
			while (got < size)
			{
				const Int n = file->read(&bytes[size_t(got)], size - got);
				if (n <= 0)
					break;
				got += n;
			}
			read = got == size;
			if (!read)
				why = "the file could not be read whole";
		}
		catch (...)
		{
			why = "out of memory";
		}
	}
	file->close();
	std::unique_ptr<rtsmovie::Playback> playback;
	if (read)
		playback = rtsmovie::Playback::open(std::move(bytes), &why);
	if (playback)
	{
		const rtsmovie::Info &info = playback->info();
		// The sound to the audio manager's movie output (Bink's sound track).
		if (info.hasAudio && m_audioValid && TheAudio && TheAudio->getHandleForBink())
		{
			if (rtsmovie::AudioDevice *device = dynamic_cast<rtsmovie::AudioDevice *>(TheAudio))
			{
				std::shared_ptr<rtsmovie::AudioChannel> channel = device->openMovieChannel(info.audioRate, info.audioChannels);
				if (channel)
				{
					playback->attachAudio(channel);
					record.audio = true;
				}
			}
		}
		playback->setGain(movieGain(m_volume));
		// The loading screens' movies step every frame (the header; batch 42b).
		record.exact = TheGlobalData && TheGlobalData->m_loadScreenRender;
		playback->setStepping(record.exact ? rtsmovie::Stepping::Exact : rtsmovie::Stepping::Clock);
		if (!playback->start(&why))
			playback.reset();
	}
	if (!playback)
	{
		record.why = why;
		if (logging())
			std::printf("video: cannot play %s (%s): %s\n", title.str(), path, why.c_str());
		DEBUG_LOG(("NativeVideoPlayer: cannot play %s (%s): %s", title.str(), path, why.c_str()));
		remember(record);
		return nullptr;
	}
	const rtsmovie::Info &info = playback->info();
	record.opened = true;
	record.width = info.width;
	record.height = info.height;
	record.frameCount = info.frameCount;
	if (logging())
		std::printf("video: open %s (%s): %dx%d, %d frames at %d/%d, stepping %s, sound %s\n", title.str(), path, info.width, info.height,
			info.frameCount, info.fpsNum, info.fpsDen, record.exact ? "every frame" : "by the clock",
			record.audio ? "to the audio device" : info.hasAudio ? "not played (no audio device)" : "none");
	remember(record);
	NativeVideoStream *stream = NEW NativeVideoStream(std::move(playback), title, path);
	stream->m_next = m_firstStream;
	stream->m_player = this;
	m_firstStream = stream;
	return stream;
}

VideoStreamInterface *NativeVideoPlayer::open(AsciiString movieTitle)
{
	const Video *video = getVideo(movieTitle);
	if (video == nullptr)
	{
		if (logging())
			std::printf("video: no movie named %s in Video.ini\n", movieTitle.str());
		return nullptr;
	}
	// BinkVideoPlayer::open's order: the mod's, the language's, the game's.
	char path[_MAX_PATH];
	Bool found = FALSE;
	if (TheGlobalData->m_modDir.isNotEmpty())
	{
		snprintf(path, sizeof(path), "%s%s\\%s.%s", TheGlobalData->m_modDir.str(), VIDEO_PATH, video->m_filename.str(), VIDEO_EXT);
		if (VideoStreamInterface *stream = openFile(movieTitle, path, &found))
			return stream;
	}
	snprintf(path, sizeof(path), VIDEO_LANG_PATH_FORMAT, GetRegistryLanguage().str(), video->m_filename.str(), VIDEO_EXT);
	Bool anyFound = found;
	VideoStreamInterface *stream = openFile(movieTitle, path, &found);
	anyFound = anyFound || found;
	if (stream == nullptr)
	{
		// (Also after a localized file that does not play: BinkOpen answered null either way.)
		snprintf(path, sizeof(path), "%s\\%s.%s", VIDEO_PATH, video->m_filename.str(), VIDEO_EXT);
		stream = openFile(movieTitle, path, &found);
		anyFound = anyFound || found;
	}
	if (stream == nullptr && !anyFound)
	{
		NativeVideoRecord record;
		record.title = movieTitle.str();
		record.path = video->m_filename.str();
		record.why = "no such file";
		remember(record);
		if (logging())
			std::printf("video: cannot play %s: no file %s.%s\n", movieTitle.str(), video->m_filename.str(), VIDEO_EXT);
	}
	return stream;
}

VideoStreamInterface *NativeVideoPlayer::load(AsciiString movieTitle)
{
	return open(movieTitle);	// as BinkVideoPlayer
}

void NativeVideoPlayer::streamClosed(NativeVideoStream *stream)
{
	NativeVideoRecord record;
	record.title = stream->m_title.str();
	record.path = stream->m_path;
	record.opened = true;
	record.closed = true;
	const rtsmovie::Info &info = stream->m_playback->info();
	record.width = info.width;
	record.height = info.height;
	record.frameCount = info.frameCount;
	record.lastIndex = stream->m_playback->frameIndex();
	record.clockMicros = stream->m_playback->clockMicros();
	record.stats = stream->m_playback->stats();
	record.renders = stream->m_renders;
	record.renderFailures = stream->m_renderFailures;
	for (auto it = records().rbegin(); it != records().rend(); ++it)
	{
		if (it->opened && !it->closed && it->title == record.title && it->path == record.path)
		{
			record.audio = it->audio;
			record.exact = it->exact;
			break;
		}
	}
	if (logging())
		std::printf("video: close %s at frame %d of %d (%.2f s): shown %d, skipped %d, held %d, decoded %d, errors %d, renders %d (%d failed), sound %lld frames, clock %s%s\n",
			record.title.c_str(), record.lastIndex, record.frameCount, record.clockMicros / 1e6, record.stats.shown, record.stats.skipped, record.stats.holds,
			record.stats.decoded, record.stats.decodeErrors, record.renders, record.renderFailures, (long long)record.stats.audioFrames,
			record.stats.audioClock ? "sound" : "wall", record.stats.endedEarly ? ", data ended early" : "");
	remember(record);
}

const std::vector<NativeVideoRecord> &NativeVideoPlayer::history()
{
	return records();
}
