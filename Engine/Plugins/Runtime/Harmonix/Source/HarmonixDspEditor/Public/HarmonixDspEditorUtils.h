// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HarmonixDsp/Modulators/Settings/AdsrSettings.h"
#include "DSP/AlignedBuffer.h"

namespace Harmonix::Dsp::Editor
{
	void HARMONIXDSPEDITOR_API GenerateAdsrEnvelope(const FAdsrSettings& InAdsrSettings, float SustainTime, float SampleRate, Audio::FAlignedFloatBuffer& OutBuffer);
}
