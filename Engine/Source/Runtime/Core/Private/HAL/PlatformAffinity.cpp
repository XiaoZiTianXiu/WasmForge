// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HAL/PlatformAffinity.h"

#include "Misc/Optional.h"

namespace UE::HAL
{
	/** Stores the overridden value for the audio render thread. */
	static TOptional<uint64> AudioRenderThreadMask;
}

void FPlatformAffinity::SetAudioRenderThreadMask(const uint64 InNewValue)
{
	UE::HAL::AudioRenderThreadMask.Emplace(InNewValue);
}

const uint64 FPlatformAffinity::GetAudioRenderThreadMask()
{
	return UE::HAL::AudioRenderThreadMask.Get(FPlatformAffinityBase::GetAudioRenderThreadMask());
}
