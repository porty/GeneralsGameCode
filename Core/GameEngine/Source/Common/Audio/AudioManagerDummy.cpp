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

// FILE: AudioManagerDummy.cpp ////////////////////////////////////////////////////////////////////
// The device-free headless AudioManager; see AudioManagerDummy.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#ifdef _WIN32
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine
#else
#include "Precompiled/PreRTSPortable.h"
#endif

#include "Common/AudioManagerDummy.h"

#include "Common/AudioEventInfo.h"
#include "Common/AudioEventRTS.h"
#include "Common/PlayerList.h"

AudioManagerDummy::AudioManagerDummy()
{
	for (size_t i = 0; i < ARRAY_SIZE(m_discarded); ++i)
		m_discarded[i] = 0;
}

// Requests made after the last update (a drawable's ambient sound stopped while
// GameLogic::reset destroys the objects, a bridge's for one) are released here,
// as MilesAudioManager::reset does with removeAllAudioRequests.
AudioManagerDummy::~AudioManagerDummy()
{
	removeAllAudioRequests();
}

void AudioManagerDummy::update()
{
	processRequestList();
}

// A drawable's customized ambient sound (Zero Hour, Drawable::xfer on a load)
// is a level-specific AudioEventInfo the manager owns; MilesAudioManager::reset
// deletes those (removeLevelSpecificAudioEventInfos). Without that the next
// load's addAudioEventInfo found the name taken, copied the new info over the
// old one and dropped it (a leak, batch 46).
void AudioManagerDummy::reset()
{
	AudioManager::reset();
	processRequestList();
	removeLevelSpecificAudioEventInfos();
}

void AudioManagerDummy::processRequestList()
{
	// What MilesAudioManager::processRequestList does with a request it cannot play: the
	// request (and with it the pending event's reference) is released.
	for (std::list<AudioRequest*>::iterator it = m_audioRequests.begin(); it != m_audioRequests.end(); ++it)
	{
		AudioRequest *req = *it;
		if (req->m_request >= AR_Play && req->m_request <= AR_Stop)
			++m_discarded[req->m_request];
		releaseAudioRequest(req);
	}
	m_audioRequests.clear();
}

UnsignedInt AudioManagerDummy::getDiscardedRequestCount(RequestType type) const
{
	return (type >= AR_Play && type <= AR_Stop) ? m_discarded[type] : 0;
}

Bool AudioManagerDummy::shouldPlayLocally(const AudioEventRTS *audioEvent)
{
	if (ThePlayerList != nullptr)
		return AudioManager::shouldPlayLocally(audioEvent);

	const AudioEventInfo *ei = audioEvent->getAudioEventInfo();
	return ei->m_soundType == AT_Music || BitIsSet(ei->m_type, ST_EVERYONE);
}
