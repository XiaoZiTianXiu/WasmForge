// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AudioDeviceManager.h"
#include "AudioMixerDevice.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SampleBufferIO.h"
#include "UObject/StrongObjectPtr.h"

BEGIN_DEFINE_SPEC(
	FGeneratedSoundWavePlaybackSpec,
	TEXT("Audio.Mixer.GeneratedSoundWavePlayback"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

	TStrongObjectPtr<USoundWave> Wave;
	IConsoleVariable* DisableAppVolume = nullptr;
	int32 PreviousDisableAppVolume = 0;

	static UWorld* FindWorld()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.World() && (Context.WorldType == EWorldType::Game || Context.WorldType == EWorldType::PIE || Context.WorldType == EWorldType::Editor))
			{
				return Context.World();
			}
		}
		return nullptr;
	}

END_DEFINE_SPEC(FGeneratedSoundWavePlaybackSpec)

void FGeneratedSoundWavePlaybackSpec::Define()
{
	BeforeEach([this]()
	{
		// An unfocused, unattended editor otherwise mutes its realtime device.
		DisableAppVolume = IConsoleManager::Get().FindConsoleVariable(TEXT("au.DisableAppVolume"));
		if (DisableAppVolume)
		{
			PreviousDisableAppVolume = DisableAppVolume->GetInt();
			DisableAppVolume->Set(1, ECVF_SetByCode);
		}
	});

	AfterEach([this]()
	{
		if (DisableAppVolume)
		{
			DisableAppVolume->Set(PreviousDisableAppVolume, ECVF_SetByCode);
		}
		if (Wave.IsValid() && GEngine && GEngine->GetAudioDeviceManager())
		{
			GEngine->GetAudioDeviceManager()->StopSoundsUsingResource(Wave.Get());
		}
		Wave.Reset();
	});

	// A wave that isn't written to an asset used to come back with no audio data, so it played as silence.
	LatentIt(TEXT("plays a wave generated from a buffer through the mixer"), FTimespan::FromSeconds(10.0), [this](const FDoneDelegate& Done)
	{
		FAudioDeviceManager* DeviceManager = FAudioDeviceManager::Get();
		Audio::FMixerDevice* MixerDevice = DeviceManager ? static_cast<Audio::FMixerDevice*>(DeviceManager->GetMainAudioDeviceHandle().GetAudioDevice()) : nullptr;
		UWorld* World = FindWorld();
		if (!MixerDevice || !World)
		{
			AddInfo(TEXT("Skipped: no audio mixer device or world, as with -nosound"));
			Done.Execute();
			return;
		}

		// A loud 1 second square wave.
		TArray<int16> Samples;
		Samples.SetNumUninitialized(48000);
		for (int32 Index = 0; Index < Samples.Num(); ++Index)
		{
			Samples[Index] = ((Index / 50) % 2 != 0) ? 16000 : -16000;
		}
		Audio::FSoundWavePCMWriter Writer;
		Wave.Reset(Writer.SynchronouslyWriteSoundWave(Audio::TSampleBuffer<>(Samples.GetData(), Samples.Num(), 1, 48000)));
		if (!TestTrue(TEXT("Wave"), Wave.IsValid()))
		{
			Done.Execute();
			return;
		}

		MixerDevice->StartRecording(nullptr, 2.0f);
		UGameplayStatics::PlaySound2D(World, Wave.Get());

		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, MixerDevice, Done](float)
		{
			float NumChannels = 0.0f;
			float SampleRate = 0.0f;
			const Audio::FAlignedFloatBuffer& Recorded = MixerDevice->StopRecording(nullptr, NumChannels, SampleRate);
			float Peak = 0.0f;
			for (const float Sample : Recorded)
			{
				Peak = FMath::Max(Peak, FMath::Abs(Sample));
			}
			TestTrue(FString::Printf(TEXT("Recorded peak %.3f over %d samples is audible"), Peak, Recorded.Num()), Peak > 0.1f);
			Done.Execute();
			return false;
		}), 0.5f);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
