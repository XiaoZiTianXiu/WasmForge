// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IAudioModulationDebugDataProvider.h"

#if WITH_AUDIOMODULATION
#if !UE_BUILD_SHIPPING

void AudioModulation::IDebugDataProvider::GetControlBusDebugInfo(TArray<FControlBusDebugInfo>& OutDebugInfo) {}
void AudioModulation::IDebugDataProvider::GetControlBusMixDebugInfo(TArray<FControlBusMixDebugInfo>& OutDebugInfo) {}

#endif // !UE_BUILD_SHIPPING
#endif // WITH_AUDIOMODULATION

