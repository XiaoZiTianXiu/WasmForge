// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioMixerCoreCVars.h"

#include "HAL/IConsoleManager.h"

namespace AudioMixerCoreCVars
{
	static int32 NonRealtimeUseDeviceSampleRate = 1;
	static FAutoConsoleVariableRef CVarNonRealtimeUseDeviceSampleRate(
		TEXT("au.nrt.UseDeviceSampleRate"),
		NonRealtimeUseDeviceSampleRate,
		TEXT("When set to 1, the non-realtime renderer runs at the sample rate its device opens the stream with (the platform's AudioSampleRate setting).\n")
		TEXT("When set to 0, it always reports 48 kHz, so rendered time and written files are wrong for any other device sample rate."),
		ECVF_SaveForNextBoot);

	bool ShouldNonRealtimeUseDeviceSampleRate()
	{
		return NonRealtimeUseDeviceSampleRate != 0;
	}
}
