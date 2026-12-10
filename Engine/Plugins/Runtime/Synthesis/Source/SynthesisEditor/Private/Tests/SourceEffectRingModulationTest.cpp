// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/AllOf.h"
#include "UObject/Script.h"
#include "Sound/AudioBus.h"
#include "Sound/SoundEffectPreset.h"
#include "SourceEffects/SourceEffectRingModulation.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

BEGIN_DEFINE_SPEC(
	FSourceEffectRingModulationSpec,
	TEXT("Audio.Synthesis.SourceEffectRingModulation"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FSourceEffectRingModulationSpec)

void FSourceEffectRingModulationSpec::Define()
{
	// The default device id isn't a live device, as after the effect's device has been destroyed.
	It(TEXT("applies a preset with an audio bus modulator when its audio device doesn't exist"), [this]()
	{
		TStrongObjectPtr<USourceEffectRingModulationPreset> Preset(NewObject<USourceEffectRingModulationPreset>(GetTransientPackage()));
		FSourceEffectRingModulationSettings Settings;
		Settings.AudioBusModulator = NewObject<UAudioBus>(GetTransientPackage());
		{
			// Outside a script guard SetSettings only updates running effects, and the instance would start without the bus.
			FEditorScriptExecutionGuard ScriptGuard;
			Preset->SetSettings(Settings);
		}

		FSoundEffectSourceInitData InitData;
		InitData.SampleRate = 48000.0f;
		InitData.NumSourceChannels = 1;
		InitData.ParentPresetUniqueId = Preset->GetUniqueID();
		TSharedPtr<FSourceEffectRingModulation, ESPMode::ThreadSafe> Effect = USoundEffectPreset::CreateInstance<FSoundEffectSourceInitData, FSourceEffectRingModulation>(InitData, *Preset);
		if (!TestTrue(TEXT("Effect created"), Effect.IsValid())
			|| !TestNotNull(TEXT("Audio bus modulator survives creating the effect"), Preset->GetSettings().AudioBusModulator.Get()))
		{
			return;
		}

		Effect->OnPresetChanged();

		// Still processes, with the modulator left unpatched.
		TArray<float> Input;
		Input.Init(0.5f, 256);
		TArray<float> Output;
		Output.SetNumZeroed(Input.Num());
		FSoundEffectSourceInputData InputData;
		InputData.InputSourceEffectBufferPtr = Input.GetData();
		InputData.NumSamples = Input.Num();
		Effect->ProcessAudio(InputData, Output.GetData());
		TestTrue(TEXT("Output is finite"), Algo::AllOf(Output, [](float Sample) { return FMath::IsFinite(Sample); }));

		USoundEffectPreset::UnregisterInstance(Effect);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
