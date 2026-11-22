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

// The native client's video player (batch 42; RTS_BUILD_FFMPEG_VIDEO): the
// engine's VideoPlayer / VideoStream over MoviePlayback.h (FFmpeg's Bink
// decoders on a thread of each stream's own), BinkVideoPlayer's behaviour:
// - open(title) finds the movie as BinkVideoPlayer does, in its order: the
//   mod's Data\Movies, Data/<language>/Movies (the registry's language), then
//   Data\Movies, each as <Video.ini's Filename>.bik; read through the engine's
//   file system (loose files, the .big archives; the native local file system
//   matches names without case) whole into memory (BINKPRELOADALL);
// - the sound goes to TheAudio's movie output when it has one
//   (getHandleForBink: the OpenAL manager, MovieAudio.h), at Bink's volume
//   (the speech volume x 0.8, never 0); without one (the device-free audio
//   manager, no device, a provider change) the movie plays silent by the wall
//   clock;
// - a movie that cannot be found, read or decoded answers null (the engine
//   goes on as when binkw32 opens nothing: the next intro state, the loading
//   screen without its movie, ...);
// - (batch 42b) a movie opened while the engine shows a loading screen
//   (TheGlobalData->m_loadScreenRender, set by GameLogic::startNewGame
//   before the load screen's init: the campaign's movie, the Generals
//   Challenge's background, portraits and "VS") steps one frame per
//   frameNext (rtsmovie::Stepping::Exact: LoadScreen.cpp acts on exact frame
//   numbers); every other one (the intro, shell and in-game window movies,
//   script movies, the score screen's, opened before it sets the flag) steps
//   by the clock (Stepping::Clock: late frames skipped; those loops only
//   wait for the last frame or the wrap).
// Created by W3DGameClient.h's native shadow (w3dnative::createVideoPlayer);
// RTS_NATIVE_VIDEO=off keeps BinkVideoPlayer (no movies). RTS_NATIVE_VIDEO_LOG=1
// prints a line ("video: ...") for each movie opened, refused and closed.
#pragma once

#include "GameClient/VideoPlayer.h"
#include "NativeVideoDevice/MoviePlayback.h"

#include <memory>
#include <string>
#include <vector>

class NativeVideoPlayer;

class NativeVideoStream : public VideoStream
{
	friend class NativeVideoPlayer;

public:
	virtual void update() override;
	virtual Bool isFrameReady() override;
	virtual void frameDecompress() override;
	virtual void frameRender(VideoBuffer *buffer) override;
	virtual void frameNext() override;
	virtual Int frameIndex() override;
	virtual Int frameCount() override;
	virtual void frameGoto(Int index) override;
	virtual Int height() override;
	virtual Int width() override;

	rtsmovie::Playback &playback() { return *m_playback; }
	const AsciiString &title() const { return m_title; }

	/// Tests (the W3D driver): FN(stream, the new frameIndex(), CONTEXT) after
	/// every frameNext() of every stream, on the engine's thread; null: none.
	typedef void (*FrameObserver)(NativeVideoStream &stream, Int index, void *context);
	static void setFrameObserver(FrameObserver fn, void *context);

protected:
	NativeVideoStream(std::unique_ptr<rtsmovie::Playback> playback, const AsciiString &title, const std::string &path);
	virtual ~NativeVideoStream() override;

	std::unique_ptr<rtsmovie::Playback> m_playback;
	AsciiString m_title;
	std::string m_path;
	Int m_renders;
	Int m_renderFailures;
};

/// What a stream did (NativeVideoPlayer::history; the test driver's checks).
struct NativeVideoRecord
{
	std::string title, path;
	bool opened = false;		///< false: refused (why)
	std::string why;
	int width = 0, height = 0, frameCount = 0;
	bool audio = false;			///< its sound went to an audio channel
	bool exact = false;			///< stepped one frame per frameNext (opened during a loading screen; batch 42b)
	bool closed = false;
	int lastIndex = -1;			///< frameIndex() when closed
	int64_t clockMicros = 0;	///< the movie's clock when closed (MoviePlayback's clockMicros)
	int renders = 0, renderFailures = 0;
	rtsmovie::Stats stats;		///< when closed
};

class NativeVideoPlayer : public VideoPlayer
{
public:
	NativeVideoPlayer();
	virtual ~NativeVideoPlayer() override;

	virtual void init() override;
	virtual void deinit() override;
	virtual void reset() override;
	virtual void update() override;
	virtual void loseFocus() override;
	virtual void regainFocus() override;
	virtual VideoStreamInterface *open(AsciiString movieTitle) override;
	virtual VideoStreamInterface *load(AsciiString movieTitle) override;
	virtual void notifyVideoPlayerOfNewProvider(Bool nowHasValid) override;
	virtual void setVolume(Real volume) override;

	/// Bink's volume for a speech volume (BinkVideoPlayer::calculateMovieAudioVolume
	/// over 32768, the unit gain).
	static Real movieGain(Real speechVolume);

	/// Every stream opened or refused since the process started, oldest first
	/// (at most 256 kept).
	static const std::vector<NativeVideoRecord> &history();

	void streamClosed(NativeVideoStream *stream);

private:
	VideoStreamInterface *openFile(const AsciiString &title, const char *path, Bool *found);
	Bool m_audioValid;	///< the audio manager's handle may be asked for (notifyVideoPlayerOfNewProvider)
	Real m_volume;
};
