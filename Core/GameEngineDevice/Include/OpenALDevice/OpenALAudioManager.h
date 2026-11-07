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
// RTS_BUILD_OPENAL_AUDIO). A skeleton: it opens the OpenAL device and context,
// reports devices as the engine's audio providers and keeps the listener where
// the engine puts it; playing the engine's events (decoding the game's sound
// files, 2D/3D samples, streams, music) is still to come, so requests are
// released as AudioManagerDummy releases them. With OpenAL Soft's null backend
// (ALSOFT_DRIVERS=null) it runs without sound hardware, which the tests use.
#pragma once

#include "Common/AudioManagerDummy.h"

#include <vector>

typedef struct ALCdevice ALCdevice;
typedef struct ALCcontext ALCcontext;

class OpenALAudioManager : public AudioManagerDummy
{
public:
	OpenALAudioManager();
	virtual ~OpenALAudioManager() override;

	virtual void init() override;
	// AudioManagerDummy's request handling, then the listener to the device.
	virtual void update() override;

	virtual void openDevice() override;
	virtual void closeDevice() override;
	virtual void *getDevice() override { return m_device; }

	// The OpenAL devices (ALC_ALL_DEVICES_SPECIFIER, else ALC_DEVICE_SPECIFIER)
	// are the providers; the selected one is opened by openDevice.
	virtual UnsignedInt getProviderCount() const override;
	virtual AsciiString getProviderName(UnsignedInt providerNum) const override;
	virtual UnsignedInt getProviderIndex(AsciiString providerName) const override;
	virtual void selectProvider(UnsignedInt providerNdx) override;
	virtual void unselectProvider() override;
	virtual UnsignedInt getSelectedProvider() const override { return m_selectedProvider; }

	// The opened device's name, empty if none.
	AsciiString getOpenedDeviceName() const;
	// A test of the device path: plays SECONDS of a sine at HZ (16-bit mono) on a
	// new source; returns whether the source reached AL_PLAYING (the source and
	// buffer are freed after).
	Bool playTestTone(Real hz, Real seconds);

protected:
	virtual void setDeviceListenerPosition() override;

private:
	void enumerateDevices();

	ALCdevice *m_device;
	ALCcontext *m_context;
	std::vector<AsciiString> m_devices;
	UnsignedInt m_selectedProvider;
};
