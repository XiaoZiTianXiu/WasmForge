// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace Audio
{
	class UE_EXPERIMENTAL(5.8, "AudioMixer Generator Source API is experimental and likely to change.") IAudioMixerGeneratorSource
	{
	public:
		virtual ~IAudioMixerGeneratorSource() = default;

		virtual void Play() = 0;
		virtual void Stop() = 0;

		virtual bool IsDone() = 0;
	};
}
