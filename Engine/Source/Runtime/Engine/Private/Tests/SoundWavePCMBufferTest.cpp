// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreGlobals.h"
#include "Sound/SampleBufferIO.h"
#include "Sound/SoundGenerator.h"
#include "Sound/SoundWavePCMBuffer.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/StrongObjectPtr.h"

BEGIN_DEFINE_SPEC(
	FSoundWavePCMBufferSpec,
	TEXT("Audio.Engine.SoundWavePCMBuffer"),
	EAutomationTestFlags::EngineFilter | EAutomationTestFlags_ApplicationContextMask)

	static constexpr int32 TestSampleRate = 48000;

	// A ramp, so every sample says where it came from.
	static TArray<int16> MakeRamp(int32 NumSamples)
	{
		TArray<int16> Samples;
		Samples.SetNumUninitialized(NumSamples);
		for (int32 Index = 0; Index < NumSamples; ++Index)
		{
			Samples[Index] = static_cast<int16>(Index % 30000);
		}
		return Samples;
	}

	static ISoundGeneratorPtr CreateGenerator(USoundWave& Wave, float StartTime = 0.0f)
	{
		FSoundGeneratorInitParams Params;
		Params.SampleRate = TestSampleRate;
		Params.NumChannels = Wave.NumChannels;
		Params.StartTime = StartTime;
		return Wave.CreateSoundGenerator(Params);
	}

	static TArray<float> Render(ISoundGenerator& Generator, int32 NumSamples)
	{
		TArray<float> Output;
		Output.SetNumZeroed(NumSamples);
		int32 NumWritten = 0;
		while (NumWritten < NumSamples)
		{
			const int32 Written = Generator.GetNextBuffer(Output.GetData() + NumWritten, NumSamples - NumWritten);
			if (Written <= 0)
			{
				break;
			}
			NumWritten += Written;
		}
		Output.SetNum(NumWritten);
		return Output;
	}

	void ExpectSamples(const FString& What, TConstArrayView<float> Rendered, TConstArrayView<int16> Expected)
	{
		if (!TestEqual(What + TEXT(" length"), Rendered.Num(), Expected.Num()))
		{
			return;
		}
		for (int32 Index = 0; Index < Expected.Num(); ++Index)
		{
			if (Rendered[Index] != Expected[Index] / 32768.0f)
			{
				AddError(FString::Printf(TEXT("%s differs at sample %d: %f vs %d"), *What, Index, Rendered[Index], Expected[Index]));
				return;
			}
		}
	}

END_DEFINE_SPEC(FSoundWavePCMBufferSpec)

void FSoundWavePCMBufferSpec::Define()
{
	Describe(TEXT("Sound Wave PCM Buffer"), [this]()
	{
		It(TEXT("plays its samples from the start on every playback, including overlapping ones"), [this]()
		{
			const TArray<int16> Ramp = MakeRamp(4800 * 2);
			TStrongObjectPtr<USoundWavePCMBuffer> Wave(NewObject<USoundWavePCMBuffer>());
			Wave->SetPCMData(Ramp, 2, TestSampleRate);
			TestEqual(TEXT("Duration"), Wave->Duration, 0.1f, UE_KINDA_SMALL_NUMBER);
			TestEqual(TEXT("Channels"), Wave->NumChannels, 2);
			TestEqual(TEXT("Sample rate"), Wave->GetSampleRateForCurrentPlatform(), static_cast<float>(TestSampleRate));

			ISoundGeneratorPtr First = CreateGenerator(*Wave);
			ISoundGeneratorPtr Second = CreateGenerator(*Wave);
			if (!TestTrue(TEXT("Generators"), First.IsValid() && Second.IsValid()))
			{
				return;
			}
			const TArray<float> FirstHalf = Render(*First, Ramp.Num() / 2);
			ExpectSamples(TEXT("Second playback"), Render(*Second, Ramp.Num()), Ramp);
			ExpectSamples(TEXT("First playback, first half"), FirstHalf, TConstArrayView<int16>(Ramp).Left(Ramp.Num() / 2));
			ExpectSamples(TEXT("First playback, second half"), Render(*First, Ramp.Num()), TConstArrayView<int16>(Ramp).RightChop(Ramp.Num() / 2));
			TestTrue(TEXT("Finished"), First->IsFinished());

			ISoundGeneratorPtr Replay = CreateGenerator(*Wave);
			ExpectSamples(TEXT("Replay"), Render(*Replay, Ramp.Num()), Ramp);
		});

		It(TEXT("drops a trailing partial frame so looping stays aligned"), [this]()
		{
			TStrongObjectPtr<USoundWavePCMBuffer> Wave(NewObject<USoundWavePCMBuffer>());
			Wave->SetPCMData(MakeRamp(481), 2, TestSampleRate);
			TestEqual(TEXT("Samples"), Wave->GetPCMData().Num(), 480);
			TestEqual(TEXT("Frames"), static_cast<int32>(Wave->GetNumFrames()), 240);
		});

		It(TEXT("can be read back with the PCM loader"), [this]()
		{
			const TArray<int16> Ramp = MakeRamp(960);
			TStrongObjectPtr<USoundWavePCMBuffer> Wave(NewObject<USoundWavePCMBuffer>());
			Wave->SetPCMData(Ramp, 2, TestSampleRate);
			bool bLoaded = false;
			Audio::FSoundWavePCMLoader Loader;
			Loader.LoadSoundWave(Wave.Get(), [this, &Ramp, &bLoaded](const USoundWave*, const Audio::FSampleBuffer& Buffer)
			{
				bLoaded = true;
				TestEqual(TEXT("Channels"), Buffer.GetNumChannels(), 2);
				TestTrue(TEXT("Samples"), TArray<int16>(Buffer.GetData(), Buffer.GetNumSamples()) == Ramp);
			}, true);
			TestTrue(TEXT("Loaded"), bLoaded);
		});

		It(TEXT("starts at the play start time"), [this]()
		{
			const TArray<int16> Ramp = MakeRamp(4800);
			TStrongObjectPtr<USoundWavePCMBuffer> Wave(NewObject<USoundWavePCMBuffer>());
			Wave->SetPCMData(Ramp, 1, TestSampleRate);
			ISoundGeneratorPtr Generator = CreateGenerator(*Wave, 0.05f);
			ExpectSamples(TEXT("Playback"), Render(*Generator, Ramp.Num()), TConstArrayView<int16>(Ramp).RightChop(2400));
		});

		It(TEXT("loops when looping is on"), [this]()
		{
			const TArray<int16> Ramp = MakeRamp(480);
			TStrongObjectPtr<USoundWavePCMBuffer> Wave(NewObject<USoundWavePCMBuffer>());
			Wave->SetPCMData(Ramp, 1, TestSampleRate);
			Wave->bLooping = true;
			ISoundGeneratorPtr Generator = CreateGenerator(*Wave);
			const TArray<float> Rendered = Render(*Generator, Ramp.Num() * 2 + 10);
			ExpectSamples(TEXT("First pass"), TConstArrayView<float>(Rendered).Left(Ramp.Num()), Ramp);
			ExpectSamples(TEXT("Second pass"), TConstArrayView<float>(Rendered).Mid(Ramp.Num(), Ramp.Num()), Ramp);
			TestFalse(TEXT("Finished"), Generator->IsFinished());
		});

		It(TEXT("makes a silent wave from an empty buffer"), [this]()
		{
			TStrongObjectPtr<USoundWavePCMBuffer> Wave(NewObject<USoundWavePCMBuffer>());
			Wave->SetPCMData({}, 0, 0);
			TestEqual(TEXT("Duration"), Wave->Duration, 0.0f);
			ISoundGeneratorPtr Generator = CreateGenerator(*Wave);
			TestTrue(TEXT("Generator has already finished, so the voice ends"), Generator.IsValid() && Generator->IsFinished());
		});
	});

	Describe(TEXT("Sound Wave PCM Writer"), [this]()
	{
		It(TEXT("returns a playable wave when not writing an asset"), [this]()
		{
			const TArray<int16> Ramp = MakeRamp(4800 * 2);
			Audio::FSoundWavePCMWriter Writer;
			TStrongObjectPtr<USoundWave> Wave(Writer.SynchronouslyWriteSoundWave(Audio::TSampleBuffer<>(Ramp.GetData(), Ramp.Num(), 2, TestSampleRate)));
			if (!TestTrue(TEXT("Wave plays its own samples"), Wave.IsValid() && Wave->IsA<USoundWavePCMBuffer>()))
			{
				return;
			}
			TestEqual(TEXT("Duration"), Wave->Duration, 0.1f, UE_KINDA_SMALL_NUMBER);
			TestEqual(TEXT("Channels"), Wave->NumChannels, 2);
			ISoundGeneratorPtr Generator = CreateGenerator(*Wave);
			if (TestTrue(TEXT("Generator"), Generator.IsValid()))
			{
				ExpectSamples(TEXT("Playback"), Render(*Generator, Ramp.Num()), Ramp);
			}
		});

		It(TEXT("still mixes more than two channels down to stereo"), [this]()
		{
			TArray<int16> Samples;
			Samples.SetNumZeroed(480 * 6);
			Audio::FSoundWavePCMWriter Writer;
			TStrongObjectPtr<USoundWave> Wave(Writer.SynchronouslyWriteSoundWave(Audio::TSampleBuffer<>(Samples.GetData(), Samples.Num(), 6, TestSampleRate)));
			TestTrue(TEXT("Stereo"), Wave.IsValid() && Wave->NumChannels == 2);
		});

		LatentIt(TEXT("generates a playable wave asynchronously outside the editor"), [this](const FDoneDelegate& Done)
		{
			const TArray<int16> Ramp = MakeRamp(4800);
			TSharedRef<Audio::FSoundWavePCMWriter> Writer = MakeShared<Audio::FSoundWavePCMWriter>();
			bool bStarted = false;
			{
#if WITH_EDITOR
				// Only the routing decision reads GIsEditor, and it is made inside this call. Outside the editor it is always false.
				const TGuardValue<bool> NotEditor(GIsEditor, false);
#endif
				bStarted = Writer->BeginGeneratingSoundWaveFromBuffer(Audio::TSampleBuffer<>(Ramp.GetData(), Ramp.Num(), 1, TestSampleRate), nullptr,
					[this, Writer, Ramp, Done](const USoundWave* Result)
					{
						USoundWave* Wave = const_cast<USoundWavePCMBuffer*>(Cast<USoundWavePCMBuffer>(Result));
						if (TestNotNull(TEXT("Wave plays its own samples"), Wave))
						{
							ISoundGeneratorPtr Generator = CreateGenerator(*Wave);
							if (TestTrue(TEXT("Generator"), Generator.IsValid()))
							{
								ExpectSamples(TEXT("Playback"), Render(*Generator, Ramp.Num()), Ramp);
							}
						}
						TestTrue(TEXT("Writer done"), Writer->IsDone());
						Writer->Reset();
						Done.Execute();
					});
			}
			if (!TestTrue(TEXT("Started"), bStarted))
			{
				Done.Execute();
			}
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
