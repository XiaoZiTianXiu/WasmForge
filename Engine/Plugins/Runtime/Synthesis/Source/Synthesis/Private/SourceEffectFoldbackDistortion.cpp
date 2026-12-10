// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SourceEffects/SourceEffectFoldbackDistortion.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SourceEffectFoldbackDistortion)

void FSourceEffectFoldbackDistortion::Init(const FSoundEffectSourceInitData& InitData)
{
	bIsActive = true;
	FoldbackDistortion.Init(InitData.SampleRate, InitData.NumSourceChannels);
}

void FSourceEffectFoldbackDistortion::OnPresetChanged()
{
	GET_EFFECT_SETTINGS(SourceEffectFoldbackDistortion);

	FoldbackDistortion.SetInputGainDb(Settings.InputGainDb);
	FoldbackDistortion.SetThresholdDb(Settings.ThresholdDb);
	FoldbackDistortion.SetOutputGainDb(Settings.OutputGainDb);
}

void FSourceEffectFoldbackDistortion::ProcessAudio(const FSoundEffectSourceInputData& InData, float* OutAudioBufferData)
{
	FoldbackDistortion.ProcessAudio(InData.InputSourceEffectBufferPtr, InData.NumSamples, OutAudioBufferData);
}

void USourceEffectFoldbackDistortionPreset::SetSettings(const FSourceEffectFoldbackDistortionSettings& InSettings)
{
	UpdateSettings(InSettings);
}
