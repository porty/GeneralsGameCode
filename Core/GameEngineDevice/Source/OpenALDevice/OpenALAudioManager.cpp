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

// The OpenAL Soft platform layer's audio manager (OpenALAudioManager.h).
#include "Precompiled/PreRTSPortable.h"

#include "OpenALDevice/OpenALAudioManager.h"

#include "Common/GlobalData.h"

#include <AL/al.h>
#include <AL/alc.h>

#include <cmath>
#include <vector>

OpenALAudioManager::OpenALAudioManager() :
	m_device(nullptr), m_context(nullptr), m_selectedProvider(PROVIDER_ERROR)
{
}

OpenALAudioManager::~OpenALAudioManager()
{
	closeDevice();
}

void OpenALAudioManager::init()
{
	AudioManager::init();
	openDevice();
}

void OpenALAudioManager::update()
{
	AudioManagerDummy::update();
	setDeviceListenerPosition();
}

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

void OpenALAudioManager::openDevice()
{
	if (m_device)
		return;
	// -noaudio: no device, as MilesAudioManager::openDevice.
	if (TheGlobalData && !TheGlobalData->m_audioOn)
		return;
	enumerateDevices();
	// The selected provider, else OpenAL's default device.
	const char *name = m_selectedProvider < m_devices.size() ? m_devices[m_selectedProvider].str() : nullptr;
	m_device = alcOpenDevice(name);
	if (m_device == nullptr && name != nullptr)
		m_device = alcOpenDevice(nullptr);
	if (m_device == nullptr)
	{
		DEBUG_LOG(("OpenALAudioManager::openDevice - no OpenAL device"));
		return;
	}
	m_context = alcCreateContext(m_device, nullptr);
	if (m_context == nullptr || !alcMakeContextCurrent(m_context))
	{
		DEBUG_LOG(("OpenALAudioManager::openDevice - no OpenAL context"));
		closeDevice();
		return;
	}
	setDeviceListenerPosition();
}

void OpenALAudioManager::closeDevice()
{
	if (m_context)
	{
		if (alcGetCurrentContext() == m_context)
			alcMakeContextCurrent(nullptr);
		alcDestroyContext(m_context);
		m_context = nullptr;
	}
	if (m_device)
	{
		alcCloseDevice(m_device);
		m_device = nullptr;
	}
}

AsciiString OpenALAudioManager::getOpenedDeviceName() const
{
	if (m_device == nullptr)
		return AsciiString::TheEmptyString;
	const ALCchar *name = alcIsExtensionPresent(m_device, "ALC_ENUMERATE_ALL_EXT")
		? alcGetString(m_device, ALC_ALL_DEVICES_SPECIFIER) : alcGetString(m_device, ALC_DEVICE_SPECIFIER);
	return AsciiString(name ? name : "");
}

void OpenALAudioManager::setDeviceListenerPosition()
{
	if (m_context == nullptr)
		return;
	// The engine's coordinates: x, y on the ground, z up; OpenAL's listener
	// "up" is the engine's z, its "at" the orientation the engine keeps.
	alListener3f(AL_POSITION, m_listenerPosition.x, m_listenerPosition.y, m_listenerPosition.z);
	const ALfloat orientation[6] = { m_listenerOrientation.x, m_listenerOrientation.y, m_listenerOrientation.z, 0.0f, 0.0f, 1.0f };
	alListenerfv(AL_ORIENTATION, orientation);
}

Bool OpenALAudioManager::playTestTone(Real hz, Real seconds)
{
	if (m_context == nullptr)
		return FALSE;
	const Int rate = 22050;
	const Int count = (Int)(rate * seconds);
	if (count <= 0)
		return FALSE;
	std::vector<ALshort> samples(count);
	for (Int i = 0; i < count; ++i)
		samples[i] = (ALshort)(8000.0 * std::sin(2.0 * 3.14159265358979 * hz * i / rate));
	ALuint buffer = 0, source = 0;
	alGenBuffers(1, &buffer);
	alBufferData(buffer, AL_FORMAT_MONO16, samples.data(), (ALsizei)(count * sizeof(ALshort)), rate);
	alGenSources(1, &source);
	alSourcei(source, AL_BUFFER, (ALint)buffer);
	alSourcePlay(source);
	ALint state = 0;
	alGetSourcei(source, AL_SOURCE_STATE, &state);
	const Bool playing = alGetError() == AL_NO_ERROR && state == AL_PLAYING;
	alSourceStop(source);
	alDeleteSources(1, &source);
	alDeleteBuffers(1, &buffer);
	return playing;
}
