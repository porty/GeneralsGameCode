/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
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

// FILE: AudioManagerDummy.h //////////////////////////////////////////////////////////////////////
// A device-free AudioManager for headless processes that have no Miles build (the native
// ports). Windows keeps MilesAudioManagerDummy, which derives from the Miles manager.
//
// Everything device independent is the production AudioManager (GameAudio.cpp): the audio
// INI (AudioSettings, music, sound effects, speech, voice, MiscAudio), event lookup, handle
// allocation, volume and on/off state, and the music and sound managers that turn added
// events into AudioRequests. This class is the device: it accepts every request and
// discards it when the request list is processed, so nothing is ever heard and nothing is
// ever "playing". It owns no view: update() processes the request list without placing the
// listener (AudioManager::update reads TheTacticalView).
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Common/AudioRequest.h"
#include "Common/AudioAffect.h"
#include "Common/GameAudio.h"

class AudioManagerDummy : public AudioManager
{
public:
	AudioManagerDummy();
	virtual ~AudioManagerDummy() override;

	virtual void update() override;
	// What MilesAudioManager::reset does after AudioManager::reset: the pending requests
	// released (processRequestList) before the level's customized sounds are deleted.
	virtual void reset() override;

#if defined(RTS_DEBUG)
	virtual void audioDebugDisplay(DebugDisplayInterface *dd, void *userData, FILE *fp) override {}
#endif

	virtual void stopAudio(AudioAffect which) override {}
	virtual void pauseAudio(AudioAffect which) override {}
	virtual void resumeAudio(AudioAffect which) override {}
	virtual void pauseAmbient(Bool shouldPause) override {}
	virtual void killAudioEventImmediately(AudioHandle audioEvent) override {}

	virtual AsciiString nextMusicTrack() override { return AsciiString::TheEmptyString; }
	virtual AsciiString prevMusicTrack() override { return AsciiString::TheEmptyString; }
	virtual Bool isMusicPlaying() const override { return FALSE; }
	virtual Bool hasMusicTrackCompleted(const AsciiString &trackName, Int numberOfTimes) const override { return FALSE; }

	virtual void openDevice() override {}
	virtual void closeDevice() override {}
	virtual void *getDevice() override { return nullptr; }

	virtual void notifyOfAudioCompletion(UnsignedInt audioCompleted, UnsignedInt flags) override {}

	virtual UnsignedInt getProviderCount() const override { return 0; }
	virtual AsciiString getProviderName(UnsignedInt providerNum) const override { return AsciiString::TheEmptyString; }
	virtual UnsignedInt getProviderIndex(AsciiString providerName) const override { return 0; }
	virtual void selectProvider(UnsignedInt providerNdx) override {}
	virtual void unselectProvider() override {}
	virtual UnsignedInt getSelectedProvider() const override { return 0; }
	virtual void setSpeakerType(UnsignedInt speakerType) override {}
	virtual UnsignedInt getSpeakerType() override { return 0; }

	// No sample limit: every event the sound manager accepts becomes a request.
	virtual UnsignedInt getNum2DSamples() const override { return 0; }
	virtual UnsignedInt getNum3DSamples() const override { return 0; }
	virtual UnsignedInt getNumStreams() const override { return 0; }
	virtual UnsignedInt getNumAvailable2DSamples() const override { return 1; }
	virtual UnsignedInt getNumAvailable3DSamples() const override { return 1; }

	virtual Bool doesViolateLimit(AudioEventRTS *event) const override { return FALSE; }
	virtual Bool isPlayingLowerPriority(AudioEventRTS *event) const override { return FALSE; }
	virtual Bool isPlayingAlready(AudioEventRTS *event) const override { return FALSE; }
	virtual Bool isObjectPlayingVoice(UnsignedInt objID) const override { return FALSE; }

	virtual void adjustVolumeOfPlayingAudio(AsciiString eventName, Real newVolume) override {}
	virtual void removePlayingAudio(AsciiString eventName) override {}
	virtual void removeAllDisabledAudio() override {}

	virtual void *getHandleForBink() override { return nullptr; }
	virtual void releaseHandleForBink() override {}

	virtual void friend_forcePlayAudioEventRTS(const AudioEventRTS *eventToPlay) override {}

	virtual void processRequestList() override;

	virtual void setPreferredProvider(AsciiString providerNdx) override {}
	virtual void setPreferredSpeaker(AsciiString speakerType) override {}

	virtual Real getFileLengthMS(AsciiString strToLoad) const override { return 0.0f; }
	virtual void closeAnySamplesUsingFile(const void *fileToClose) override {}

	// Requests discarded by processRequestList, per RequestType.
	UnsignedInt getDiscardedRequestCount(RequestType type) const;
	// Requests waiting for the next processRequestList.
	UnsignedInt getPendingRequestCount() const { return UnsignedInt(m_audioRequests.size()); }

protected:
	// Until a player list exists (GameEngine::init creates it after the audio), only events
	// that need no player play locally: music and ST_EVERYONE sounds. With a player list
	// this is the production decision.
	virtual Bool shouldPlayLocally(const AudioEventRTS *audioEvent) override;

	virtual void setDeviceListenerPosition() override {}

private:
	UnsignedInt m_discarded[AR_Stop + 1];
};
