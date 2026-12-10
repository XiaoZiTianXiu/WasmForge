// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
/**
	Concrete implementation of FAudioDevice for Apple's CoreAudio
*/
#include "AudioMixer.h"
#include "AudioMixerDevice.h"
#include "AudioMixerPlatformCoreAudio.h"


class FAudioMixerModuleCoreAudio : public IAudioDeviceModule
{
public:

	virtual void StartupModule() override
	{
		IAudioDeviceModule::StartupModule();

		FModuleManager::Get().LoadModuleChecked(TEXT("AudioMixerCore"));
	}

	virtual bool IsAudioMixerModule() const override { return true; }

	virtual Audio::IAudioMixerPlatformInterface* CreateAudioMixerPlatformInterface() override
	{
		return new Audio::FMixerPlatformCoreAudio();
	}
};
IMPLEMENT_MODULE(FAudioMixerModuleCoreAudio, AudioMixerCoreAudio);
