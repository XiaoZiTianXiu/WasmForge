// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/AllOf.h"
#include "AudioPreviewLoopWave.h"
#include "AudioPreviewSubsystem.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "Components/AudioComponent.h"
#include "Editor.h"
#include "Sound/SoundWave.h"
#include "UObject/Package.h"

BEGIN_DEFINE_SPEC(
	FAudioPreviewLoopRegionSpec,
	TEXT("Audio.Editor.AudioPreviewSubsystem.PreviewSoundWaveLoopRegion"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	UAudioPreviewSubsystem* Subsystem = nullptr;

	static USoundWave* LoadSineWave()
	{
		return LoadObject<USoundWave>(nullptr, TEXT("/Engine/EngineSounds/1kSineTonePing.1kSineTonePing"));
	}

	bool HasAudio()
	{
		if (Subsystem->IsPreviewAvailable())
		{
			return true;
		}
		AddInfo(TEXT("Skipped: editor audio is unavailable"));
		return false;
	}

	// RaiseScriptError only reports from inside a script frame, which a direct C++ call doesn't have.
	void ExpectRaise(const FString& Expected, TFunction<void()>&& Call)
	{
		AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		const FString Raised = Capture.GetCapturedMessage();
		TestTrue(FString::Printf(TEXT("Raised the expected script error (got '%s')"), *Raised), Raised.Contains(Expected));
	}

END_DEFINE_SPEC(FAudioPreviewLoopRegionSpec)

void FAudioPreviewLoopRegionSpec::Define()
{
	BeforeEach([this]()
	{
		Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAudioPreviewSubsystem>() : nullptr;
		TestNotNull(TEXT("Subsystem"), Subsystem);
	});

	AfterEach([this]()
	{
		if (Subsystem)
		{
			Subsystem->StopPreview();
		}
	});

	It(TEXT("loops the region on the preview voice without changing the asset"), [this]()
	{
		USoundWave* Wave = LoadSineWave();
		if (!TestNotNull(TEXT("Sine wave"), Wave) || !HasAudio())
		{
			return;
		}
		const bool bWasLooping = Wave->bLooping != 0;
		const int32 NumTransformations = Wave->Transformations.Num();
		const bool bWasDirty = Wave->GetPackage()->IsDirty();

		Subsystem->PreviewSoundWaveLoopRegion(Wave, 0.1f, 0.2f);

		TestTrue(TEXT("Previewing"), Subsystem->IsPreviewing());
		const UAudioComponent* PreviewComponent = GEditor->GetPreviewAudioComponent();
		if (TestNotNull(TEXT("Preview component"), PreviewComponent))
		{
			TestTrue(TEXT("Plays a loop wave, not the asset"), IsValid(Cast<UAudioPreviewLoopWave>(PreviewComponent->Sound)));
			TestTrue(TEXT("Loops until stopped"), PreviewComponent->Sound && PreviewComponent->Sound->GetDuration() >= INDEFINITELY_LOOPING_DURATION);
		}
		TestEqual(TEXT("Asset looping"), Wave->bLooping != 0, bWasLooping);
		TestEqual(TEXT("Asset transformations"), Wave->Transformations.Num(), NumTransformations);
		TestEqual(TEXT("Asset dirty"), Wave->GetPackage()->IsDirty(), bWasDirty);
	});

	It(TEXT("rejects a region that is empty or outside the imported audio"), [this]()
	{
		USoundWave* Wave = LoadSineWave();
		if (!TestNotNull(TEXT("Sine wave"), Wave) || !HasAudio())
		{
			return;
		}

		ExpectRaise(TEXT("must not be null"), [this]() { Subsystem->PreviewSoundWaveLoopRegion(nullptr, 0.0f, 0.1f); });
		ExpectRaise(TEXT("LoopStartTime before LoopEndTime, got 0.2 to 0.1"), [this, Wave]() { Subsystem->PreviewSoundWaveLoopRegion(Wave, 0.2f, 0.1f); });
		ExpectRaise(TEXT("LoopStartTime before LoopEndTime, got -0.1 to 0.1"), [this, Wave]() { Subsystem->PreviewSoundWaveLoopRegion(Wave, -0.1f, 0.1f); });
		ExpectRaise(TEXT("LoopStartTime before LoopEndTime, got 0 to 1000"), [this, Wave]() { Subsystem->PreviewSoundWaveLoopRegion(Wave, 0.0f, 1000.0f); });
		ExpectRaise(TEXT("shorter than one frame"), [this, Wave]() { Subsystem->PreviewSoundWaveLoopRegion(Wave, 0.1f, 0.100001f); });
		TestFalse(TEXT("Previewing"), Subsystem->IsPreviewing());
	});

	It(TEXT("repeats its frames back to back"), [this]()
	{
		UAudioPreviewLoopWave* LoopWave = NewObject<UAudioPreviewLoopWave>(GetTransientPackage());
		LoopWave->SetLoop({ 1, 2, 3, 4, 5, 6 }, 2, 48000);

		TArray<uint8> Bytes;
		TestEqual(TEXT("Samples generated"), LoopWave->OnGeneratePCMAudio(Bytes, 8), 8);
		TestEqual(TEXT("Samples"), TArray<int16>(reinterpret_cast<const int16*>(Bytes.GetData()), Bytes.Num() / sizeof(int16)), TArray<int16>({ 1, 2, 3, 4, 5, 6, 1, 2 }));

		TestEqual(TEXT("Rounds a partial frame down"), LoopWave->OnGeneratePCMAudio(Bytes, 5), 4);
		TestEqual(TEXT("Continues where it left off"), TArray<int16>(reinterpret_cast<const int16*>(Bytes.GetData()), Bytes.Num() / sizeof(int16)), TArray<int16>({ 3, 4, 5, 6 }));
	});

	// Goes through GeneratePCMData, as the mixer does, which asks for its own callback size.
	It(TEXT("keeps the channels of a 5.1 loop in place across callbacks"), [this]()
	{
		constexpr int32 NumChannels = 6;
		TArray<int16> Samples;
		for (int32 Index = 0; Index < NumChannels * 7; ++Index)
		{
			Samples.Add(static_cast<int16>(Index));
		}
		UAudioPreviewLoopWave* LoopWave = NewObject<UAudioPreviewLoopWave>(GetTransientPackage());
		LoopWave->SetLoop(MoveTemp(Samples), NumChannels, 48000);

		TArray<int16> Buffer;
		Buffer.SetNumZeroed(4800 * NumChannels);
		for (int32 Callback = 0; Callback < 3; ++Callback)
		{
			const int32 NumGenerated = LoopWave->GeneratePCMData(reinterpret_cast<uint8*>(Buffer.GetData()), Buffer.Num()) / sizeof(int16);
			TestEqual(TEXT("Whole frames"), NumGenerated % NumChannels, 0);
			const bool bChannelsInPlace = Algo::AllOf(TArrayView<const int16>(Buffer.GetData(), NumGenerated), [Position = 0](int16 Sample) mutable { return Sample % NumChannels == Position++ % NumChannels; });
			TestTrue(FString::Printf(TEXT("Channels in place after callback %d"), Callback), bChannelsInPlace);
		}
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
