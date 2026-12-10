// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "HarmonixDsp/Effects/Settings/BiquadFilterSettings.h"
#include "HarmonixDsp/Effects/BiquadFilter.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(BiquadFilterSettings)

void FBiquadFilterSettings::GetMagnitudeResponse(
	float const* FrequenciesOfInterest, 
	int32 NumFrequencies,
	float* MagnitudeResponse, 
	float Fs)
{
	Harmonix::Dsp::Effects::FBiquadFilterCoefs Coefs(*this, Fs);
	Coefs.GetMagnitudeResponse(FrequenciesOfInterest, NumFrequencies, MagnitudeResponse);
}
