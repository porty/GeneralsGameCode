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

// The audio manager of the OpenAL Soft platform layer (native builds,
// RTS_BUILD_OPENAL_AUDIO): MilesAudioManager's behaviour over OpenAL. The
// engine's AudioManager (GameAudio.cpp, GameSounds.cpp, GameMusic.cpp) decides
// what plays; this device plays it:
//
// - 2D samples (UI sounds, unit responses) on a pool of AudioSettings'
//   SampleCount2D sources, listener-relative at the centre; 3D samples (world
//   sounds with a position) on a pool of SampleCount3D sources placed at the
//   event's position, with the event's (or the global) minimum and maximum
//   range as OpenAL's reference and maximum distance (inverse distance,
//   clamped; not compared with Miles' output). A PitchShift applies to 3D
//   samples only, as under Miles (a 2D sample's rate was reset by its file). Attack, sound and decay portions, loops, limits, priorities and
//   the killing of the lowest priority sound for a new one follow
//   MilesAudioManager.
// - Music (MP3) and speech (WAVE) are streamed through a source's buffer queue
//   (the file is read into memory when it starts; at most 64 MiB); music loops
//   until stopped, counting each pass for hasMusicTrackCompleted once its end
//   has been heard (at the sample: several passes of a short track may fall in
//   one buffer).
// - Sample files are decoded once into OpenAL buffers and kept in a cache of
//   at most AudioSettings' MaxCacheSize bytes of PCM, freed by Miles'
//   AudioFileCache's rules (unused files first, then files in use of lower
//   priority than the new one), oldest first; Miles' cache walks a hash map,
//   whose order is not the load order, so which file of a kind goes first
//   can differ.
// - Volumes: the event's volume and volume shift times its category's volume
//   (music, speech, 2D sound, 3D sound), as MilesAudioManager's
//   getEffectiveVolume, including the 3D range fade; muting, pausing, fading
//   music out over FadeAudioFrames, stopping by category.
//
// Threads: a refill thread (as Miles' timer thread streamed) keeps the streams'
// queues filled while update() is late, e.g. during a map load; it touches
// only the streams' buffers, their in-memory files and OpenAL, under one lock,
// never the engine. Everything else happens in update(): sample completion is
// found by polling the sources (Miles called back from its timer thread), so
// the next portion or pass of a sound starts up to a frame late (a short gap),
// except permanent single-file loops, which the source loops itself. Not done: Miles' "Mono Delay" filter (the
// game sets its mix to zero, so it was inaudible) and the speaker type (kept
// and reported, not applied to OpenAL's output).
//
// Movies (batch 42): getHandleForBink() is this manager as the native video
// player's sound output (rtsmovie::AudioDevice, NativeVideoDevice/MovieAudio.h;
// null while no device is open), the role Miles' DirectSound object had for
// Bink. Each movie with a sound track gets a channel of its own: a source with
// a buffer queue, fed from the channel's FIFO, which the video player's
// decoder thread fills; the refill thread services the channels with the
// streams (a movie plays on while a loading screen blocks update()). The
// channel's heard samples are the movie's clock. A channel the video player
// let go of is deleted at the next update(); closing the device orphans the
// open ones (the movie goes on by the wall clock), after telling the video
// player its handle is gone (notifyVideoPlayerOfNewProvider, as Miles'
// unselectProvider).
//
// With OpenAL Soft's null backend (ALSOFT_DRIVERS=null) it runs without sound
// hardware. setLoopback() makes openDevice() open a loopback device
// (ALC_SOFT_loopback) instead, whose mixing advances only through
// renderLoopback(): the tests use it to hear what was played, deterministically.
#pragma once

#include "Common/GameAudio.h"
#include "NativeVideoDevice/MovieAudio.h"

#include <list>
#include <memory>
#include <vector>

typedef struct ALCdevice ALCdevice;
typedef struct ALCcontext ALCcontext;

class OpenALAudioDecoder;
struct OpenALPlayingAudio;
struct OpenALStreamPump;
struct OpenALCachedSample;
class OpenALMovieChannel;

class OpenALAudioManager : public AudioManager, public rtsmovie::AudioDevice
{
public:
	OpenALAudioManager();
	virtual ~OpenALAudioManager() override;

#if defined(RTS_DEBUG)
	virtual void audioDebugDisplay(DebugDisplayInterface *dd, void *userData, FILE *fp = nullptr) override;
#endif

	// SubsystemInterface. update() places the listener from TheTacticalView when
	// there is one (AudioManager::update), then processes requests, playing and
	// fading audio and refills the streams.
	virtual void init() override;
	virtual void postProcessLoad() override;
	virtual void reset() override;
	virtual void update() override;

	virtual void stopAudio(AudioAffect which) override;
	virtual void pauseAudio(AudioAffect which) override;
	virtual void resumeAudio(AudioAffect which) override;
	virtual void pauseAmbient(Bool shouldPause) override;
	virtual void killAudioEventImmediately(AudioHandle audioEvent) override;

	virtual AsciiString nextMusicTrack() override;
	virtual AsciiString prevMusicTrack() override;
	virtual Bool isMusicPlaying() const override;
	virtual Bool hasMusicTrackCompleted(const AsciiString &trackName, Int numberOfTimes) const override;

	virtual Bool isCurrentlyPlaying(AudioHandle handle) override;

	virtual void openDevice() override;
	virtual void closeDevice() override;
	virtual void *getDevice() override { return m_device; }

	// FLAGS is the kind of the source AUDIOCOMPLETED (an OpenAL source name)
	// played: 0 sample, 1 3D sample, 2 stream.
	virtual void notifyOfAudioCompletion(UnsignedInt audioCompleted, UnsignedInt flags) override;

	// The OpenAL devices (ALC_ALL_DEVICES_SPECIFIER, else ALC_DEVICE_SPECIFIER)
	// are the providers; selecting one reopens the device on it.
	virtual UnsignedInt getProviderCount() const override;
	virtual AsciiString getProviderName(UnsignedInt providerNum) const override;
	virtual UnsignedInt getProviderIndex(AsciiString providerName) const override;
	virtual void selectProvider(UnsignedInt providerNdx) override;
	virtual void unselectProvider() override;
	virtual UnsignedInt getSelectedProvider() const override { return m_selectedProvider; }
	virtual void setSpeakerType(UnsignedInt speakerType) override { m_speakerType = speakerType; }
	virtual UnsignedInt getSpeakerType() override { return m_speakerType; }

	virtual UnsignedInt getNum2DSamples() const override { return (UnsignedInt)m_sources2D.size(); }
	virtual UnsignedInt getNum3DSamples() const override { return (UnsignedInt)m_sources3D.size(); }
	virtual UnsignedInt getNumStreams() const override { return m_numStreams; }
	virtual UnsignedInt getNumAvailable2DSamples() const override { return (UnsignedInt)m_available2D.size(); }
	virtual UnsignedInt getNumAvailable3DSamples() const override { return (UnsignedInt)m_available3D.size(); }

	virtual Bool doesViolateLimit(AudioEventRTS *event) const override;
	virtual Bool isPlayingLowerPriority(AudioEventRTS *event) const override;
	virtual Bool isPlayingAlready(AudioEventRTS *event) const override;
	virtual Bool isObjectPlayingVoice(UnsignedInt objID) const override;

	virtual void adjustVolumeOfPlayingAudio(AsciiString eventName, Real newVolume) override;
	virtual void removePlayingAudio(AsciiString eventName) override;
	virtual void removeAllDisabledAudio() override;

	// The movies' sound output (above): this manager as rtsmovie::AudioDevice
	// while a device is open, else null.
	virtual void *getHandleForBink() override;
	virtual void releaseHandleForBink() override {}
	// rtsmovie::AudioDevice: a channel for one movie's sound (null without a
	// device or an OpenAL source).
	virtual std::shared_ptr<rtsmovie::AudioChannel> openMovieChannel(int rate, int channels) override;

	virtual void friend_forcePlayAudioEventRTS(const AudioEventRTS *eventToPlay) override;

	virtual void processRequestList() override;

	virtual void setPreferredProvider(AsciiString provider) override { m_preferredProvider = provider; }
	virtual void setPreferredSpeaker(AsciiString speakerType) override { m_preferredSpeaker = speakerType; }

	// The file's length as Miles reported it (whole milliseconds by Miles' rules:
	// OpenALAudioDecoder::getMilesLengthMS), not its decoded length.
	virtual Real getFileLengthMS(AsciiString strToLoad) const override;
	virtual void closeAnySamplesUsingFile(const void *fileToClose) override;

	// --- native additions (diagnostics and tests) ---

	// Before openDevice: open an OpenAL Soft loopback device rendering stereo
	// 16-bit at RATE instead of a playback device (0: a playback device again).
	void setLoopback(Int rate) { m_loopbackRate = rate; }
	Bool isLoopback() const { return m_loopback; }
	// Mixes FRAMES stereo frames of the loopback device into OUT; false if no loopback device is open.
	Bool renderLoopback(Short *out, Int frames);

	// The opened device's name, empty if none.
	AsciiString getOpenedDeviceName() const;

	// The OpenAL source playing HANDLE (0 if none), and its AL_SOURCE_STATE (0 if none).
	UnsignedInt getSourceOfHandle(AudioHandle handle) const;
	Int getSourceState(AudioHandle handle) const;
	// The gain the source playing HANDLE was given, -1 if none.
	Real getSourceGain(AudioHandle handle) const;
	// How many sounds play, by kind.
	UnsignedInt getPlayingCount2D() const { return (UnsignedInt)m_playingSounds.size(); }
	UnsignedInt getPlayingCount3D() const { return (UnsignedInt)m_playing3DSounds.size(); }
	UnsignedInt getPlayingStreamCount() const { return (UnsignedInt)m_playingStreams.size(); }
	UnsignedInt getFadingCount() const { return (UnsignedInt)m_fadingAudio.size(); }
	// The movie channels with a source (open, or let go of and not deleted yet).
	UnsignedInt getMovieChannelCount() const { return (UnsignedInt)m_movieChannels.size(); }

	struct Statistics
	{
		UnsignedInt filesDecoded;			///< sample files decoded into the cache
		UnsignedInt decodeFailures;		///< sample or stream files that could not be opened or decoded
		UnsignedInt samplesStarted;		///< 2D and 3D sample portions started (each loop and portion counts)
		UnsignedInt streamsStarted;
		UnsignedInt completions;			///< samples and streams that reached their end
		UnsignedInt stereoPositionalRefused;	///< stereo files asked for as 3D sounds (Miles refused them too)
		UnsignedInt cacheEvictions;
		UnsignedInt cacheRefusals;		///< files that did not fit in the cache
		UnsignedInt streamUnderruns;	///< a stream's queue ran dry and was restarted
		UnsignedInt movieChannels;		///< movie channels opened
		UnsignedInt movieUnderruns;		///< a movie channel's queue ran dry with samples to come
		UnsignedInt alErrors;
		UnsignedInt64 bytesDecoded;		///< sample bytes decoded for the cache
	};
	const Statistics &getStatistics() const { return m_stats; }
	UnsignedInt getCacheBytes() const { return m_cacheBytes; }
	UnsignedInt getCacheEntryCount() const { return (UnsignedInt)m_cache.size(); }

protected:
	// Without a player list (before GameEngine::init creates it, and in tests),
	// only music and ST_EVERYONE sounds play locally; else the production rule.
	virtual Bool shouldPlayLocally(const AudioEventRTS *audioEvent) override;
	virtual void setDeviceListenerPosition() override;

private:
	typedef std::list<OpenALPlayingAudio *> PlayingList;

	void enumerateDevices();
	void createSources();
	void destroySources();
	void checkError(const char *where);

	void processRequest(AudioRequest *req);
	Bool shouldProcessRequestThisFrame(AudioRequest *req) const;
	void adjustRequest(AudioRequest *req);
	Bool checkForSample(AudioRequest *req);
	void playAudioEvent(AudioRequest *req);
	void stopAudioEvent(AudioHandle handle);

	void processPlayingList();
	void processFadingList();
	void reapMovieChannels(Bool all);
	void pollSources();
	void serviceStream(OpenALPlayingAudio *playing);

	Bool startSample(OpenALPlayingAudio *playing);	///< the event's next portion on its source
	Bool startStream(OpenALPlayingAudio *playing);
	Bool startNextLoop(OpenALPlayingAudio *playing);
	void closePortion(OpenALPlayingAudio *playing);
	void completed(OpenALPlayingAudio *playing);

	OpenALPlayingAudio *allocatePlayingAudio();
	void releaseSource(OpenALPlayingAudio *playing);
	void stopPlayingAudio(OpenALPlayingAudio *playing);
	void releasePlayingAudio(OpenALPlayingAudio *playing);
	void releaseStoppedIn(PlayingList &list);
	void rerequestPlayingAudio(OpenALPlayingAudio *playing);
	OpenALPlayingAudio *findActiveMusic(const AsciiString *trackName = nullptr) const;
	OpenALPlayingAudio *findPlaying(AudioHandle handle) const;
	void stopAllAudioImmediately();
	void stopAllSpeech();
	Bool killLowestPrioritySoundImmediately(AudioEventRTS *event);
	AudioEventRTS *findLowestPrioritySound(AudioEventRTS *event) const;

	Real getEffectiveVolume(AudioEventRTS *event) const;
	void applyVolume(OpenALPlayingAudio *playing, Real volume);
	void adjustPlayingVolume(OpenALPlayingAudio *playing);
	void applyLowPass(OpenALPlayingAudio *playing, const Coord3D *pos);
	Bool isOnScreen(const Coord3D *pos) const;

	// The sample cache (Miles' AudioFileCache).
	OpenALCachedSample *openSample(AudioEventRTS *event);
	void closeSample(OpenALCachedSample *sample);
	Bool freeCacheSpace(UnsignedInt needed, const OpenALCachedSample &forSample);
	void releaseCachedSample(OpenALCachedSample *sample);
	void clearCache();

	ALCdevice *m_device;
	ALCcontext *m_context;
	Bool m_loopback;
	Int m_loopbackRate;
	Bool m_efx;									///< ALC_EXT_EFX: the low pass filter of off-screen 3D sounds
	UnsignedInt m_lowPassFilter;
	std::vector<AsciiString> m_devices;
	UnsignedInt m_selectedProvider;
	UnsignedInt m_speakerType;
	AsciiString m_preferredProvider;
	AsciiString m_preferredSpeaker;

	std::vector<UnsignedInt> m_sources2D;		///< every 2D source; m_available2D the free ones
	std::vector<UnsignedInt> m_sources3D;
	std::vector<UnsignedInt> m_available2D;
	std::vector<UnsignedInt> m_available3D;
	UnsignedInt m_numStreams;
	OpenALStreamPump *m_pump;	///< the streams' refill thread
	std::vector<std::shared_ptr<OpenALMovieChannel> > m_movieChannels;

	PlayingList m_playingSounds;
	PlayingList m_playing3DSounds;
	PlayingList m_playingStreams;
	PlayingList m_fadingAudio;
	// friend_forcePlayAudioEventRTS's sounds (source, buffer), outside the pools
	// and the cache, as Miles' AIL_quick_load_and_play.
	std::vector<std::pair<UnsignedInt, UnsignedInt> > m_forcePlayed;
	void releaseForcePlayed(Bool all);

	std::list<OpenALCachedSample *> m_cache;
	UnsignedInt m_cacheBytes;

	Statistics m_stats;
};
