// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioSpectrumPlotStyle.h"
#include "Styling/StyleDefaults.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AudioSpectrumPlotStyle)

FAudioSpectrumPlotStyle::FAudioSpectrumPlotStyle()
{
}


const FName FAudioSpectrumPlotStyle::TypeName("FAudioSpectrumPlotStyle");

const FAudioSpectrumPlotStyle& FAudioSpectrumPlotStyle::GetDefault()
{
	static FAudioSpectrumPlotStyle Default;
	return Default;
}

