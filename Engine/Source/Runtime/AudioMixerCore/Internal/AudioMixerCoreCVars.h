// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Misc/CoreMiscDefines.h"

#define UE_API AUDIOMIXERCORE_API

// Accessors for CVars that belong to audio modules loaded after startup (NonRealtimeAudioRenderer, AudioMixer, the
// platform mixers). Boot hotfix values are applied right after the config system starts, and outside the editor
// they're dropped for any CVar that isn't registered yet, so a killswitch read at startup has to be registered in a
// module that's loaded from process start. Engine links AudioMixerCore, so CVars registered here qualify.
namespace AudioMixerCoreCVars
{
	// au.nrt.UseDeviceSampleRate: whether a non-realtime platform adopts the sample rate its stream is opened with,
	// rather than a fixed 48 kHz.
	// Temporary: remove this along with the killswitch.
	UE_INTERNAL UE_API bool ShouldNonRealtimeUseDeviceSampleRate();
}

#undef UE_API
