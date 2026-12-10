// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Sound/SoundGenerator.h"

namespace Audio
{
	class FMixerDevice;
}

class FSoundWaveData;
class FSoundWaveProxyPlayer;

namespace UE::Subsonic
{

	// A pure wave-file player. Volume scaling and relay communication are handled
	// by the outer FSubsonicGenerator wrapper.
	class FWaveGenerator : public ISoundGenerator
	{
	public:
		FWaveGenerator(TSharedRef<const FSoundWaveData> SoundWaveData, Audio::FMixerDevice* MixerDevice);

		virtual ~FWaveGenerator() override;

		virtual int32 OnGenerateAudio(float* OutAudio, int32 InNumSamples) override;
		virtual int32 GetNumChannels() const override;
		virtual bool IsFinished() const override;

	protected:
		TUniquePtr<FSoundWaveProxyPlayer> Player;
	};
}
