// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IAudioMixerGeneratorSource.h"
#include "Sound/SoundGenerator.h"

namespace Audio
{
	class FMixerDevice;

	class FAudioMixerGeneratorSource : public IAudioMixerGeneratorSource
	{
		UE_NONCOPYABLE(FAudioMixerGeneratorSource);

	public:
		FAudioMixerGeneratorSource(FMixerDevice& InMixerDevice, ISoundGeneratorRef InGenerator);
		virtual ~FAudioMixerGeneratorSource() override;

		virtual void Play() override;
		virtual void Stop() override;

		virtual bool IsDone() override;
	private:
		FMixerDevice& MixerDevice;
		int32 SourceId = INDEX_NONE;
	};
}
