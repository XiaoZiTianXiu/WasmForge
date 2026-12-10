// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SourceEffects/SourceEffectPhaser.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SourceEffectPhaser)

void FSourceEffectPhaser::Init(const FSoundEffectSourceInitData& InitData)
{
	bIsActive = true;

	Phaser.Init(InitData.SampleRate, InitData.NumSourceChannels);
}

void FSourceEffectPhaser::OnPresetChanged()
{
	GET_EFFECT_SETTINGS(SourceEffectPhaser);

	Phaser.SetFrequency(Settings.Frequency);
	Phaser.SetWetLevel(Settings.WetLevel);
	Phaser.SetQuadPhase(Settings.UseQuadraturePhase);
	Phaser.SetFeedback(Settings.Feedback);

	Phaser.SetLFOType((Audio::ELFO::Type)Settings.LFOType);
}

void FSourceEffectPhaser::ProcessAudio(const FSoundEffectSourceInputData& InData, float* OutAudioBufferData)
{
	Phaser.ProcessAudio(InData.InputSourceEffectBufferPtr, InData.NumSamples, OutAudioBufferData);
}

void USourceEffectPhaserPreset::SetSettings(const FSourceEffectPhaserSettings& InSettings)
{
	UpdateSettings(InSettings);
}
