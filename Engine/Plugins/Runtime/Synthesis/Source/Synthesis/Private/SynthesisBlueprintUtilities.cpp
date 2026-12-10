// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SynthesisBlueprintUtilities.h"
#include "DSP/Dsp.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SynthesisBlueprintUtilities)

float USynthesisUtilitiesBlueprintFunctionLibrary::GetLogFrequency(float InLinearValue, float InDomainMin, float InDomainMax, float InRangeMin, float InRangeMax)
{
	return Audio::GetLogFrequencyClamped(InLinearValue, { InDomainMin, InDomainMax }, { InRangeMin, InRangeMax });
}

float USynthesisUtilitiesBlueprintFunctionLibrary::GetLinearFrequency(float InLogFrequencyValue, float InDomainMin, float InDomainMax, float InRangeMin, float InRangeMax)
{
	return Audio::GetLinearFrequencyClamped(InLogFrequencyValue, { InDomainMin, InDomainMax }, { InRangeMin, InRangeMax });
}



