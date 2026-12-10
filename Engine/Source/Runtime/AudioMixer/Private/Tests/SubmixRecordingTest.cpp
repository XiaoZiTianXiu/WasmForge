// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AudioDeviceManager.h"
#include "AudioMixerBlueprintLibrary.h"
#include "AudioMixerDevice.h"
#include "Containers/Ticker.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "Sound/SampleBufferIO.h"

BEGIN_DEFINE_SPEC(
	FSubmixRecordingSpec,
	TEXT("Audio.Mixer.SubmixRecording"),
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	void ExpectAccepted(const FString& FileName, const FString& FilePath)
	{
		TestTrue(FString::Printf(TEXT("Accepts '%s' in '%s'"), *FileName, *FilePath), Audio::CanWriteBouncedWavFile(FileName, FilePath));
	}

	void ExpectRefused(const FString& FileName, const FString& FilePath)
	{
		AddExpectedMessagePlain(TEXT("Refusing to write wav file"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		TestFalse(FString::Printf(TEXT("Refuses '%s' in '%s'"), *FileName, *FilePath), Audio::CanWriteBouncedWavFile(FileName, FilePath));
	}

	static FString MakeNameWithEmbeddedNul()
	{
		const TCHAR Characters[] = TEXT("Take\0Extra");
		return FString::ConstructFromPtrSize(Characters, UE_ARRAY_COUNT(Characters) - 1);
	}

	static Audio::TSampleBuffer<> MakeSilentBuffer()
	{
		TArray<int16> Samples;
		Samples.SetNumZeroed(480);
		return Audio::TSampleBuffer<>(Samples.GetData(), Samples.Num(), 1, 48000);
	}

END_DEFINE_SPEC(FSubmixRecordingSpec)

void FSubmixRecordingSpec::Define()
{
	// With nothing playing, the main submix auto-disables. It used to skip recording while disabled, so a recording
	// came out shorter than the time it covered, or empty.
	LatentIt(TEXT("records silence for as long as it ran"), FTimespan::FromSeconds(10.0), [this](const FDoneDelegate& Done)
	{
		FAudioDeviceManager* DeviceManager = FAudioDeviceManager::Get();
		Audio::FMixerDevice* MixerDevice = DeviceManager ? static_cast<Audio::FMixerDevice*>(DeviceManager->GetMainAudioDeviceHandle().GetAudioDevice()) : nullptr;
		if (!TestNotNull(TEXT("Main audio device"), MixerDevice))
		{
			Done.Execute();
			return;
		}

		constexpr double RecordSeconds = 2.0;
		MixerDevice->StartRecording(nullptr, RecordSeconds);
		const double StartTime = FPlatformTime::Seconds();

		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, MixerDevice, StartTime, Done](float)
		{
			const double ElapsedSeconds = FPlatformTime::Seconds() - StartTime;
			float NumChannels = 0.0f;
			float SampleRate = 0.0f;
			const Audio::FAlignedFloatBuffer& Recorded = MixerDevice->StopRecording(nullptr, NumChannels, SampleRate);

			const double RecordedSeconds = (NumChannels > 0.0f && SampleRate > 0.0f) ? Recorded.Num() / (NumChannels * SampleRate) : 0.0;

			// The start is queued on the audio thread and the device renders in blocks, so allow some slack.
			TestTrue(FString::Printf(TEXT("Recorded %.3f s of %.3f s"), RecordedSeconds, ElapsedSeconds), RecordedSeconds >= 0.8 * ElapsedSeconds);
			Done.Execute();
			return false;
		}), RecordSeconds);
	});

	Describe(TEXT("Wav file names from Blueprint"), [this]()
	{
		It(TEXT("accepts a plain name in the bounce folder or a folder under it"), [this]()
		{
			ExpectAccepted(TEXT("Take 1"), FString());
			ExpectAccepted(TEXT("Take_1.v2"), TEXT("Session/Day 2"));
			ExpectAccepted(TEXT("Take"), TEXT("./Session"));
		});

		It(TEXT("refuses a path that goes up a folder"), [this]()
		{
			ExpectRefused(TEXT("Take"), TEXT(".."));
			ExpectRefused(TEXT("Take"), TEXT("Session/../.."));
			ExpectRefused(TEXT("Take"), TEXT("Session\\..\\.."));
		});

		It(TEXT("refuses a folder name ending in a dot or space"), [this]()
		{
			ExpectRefused(TEXT("Take"), TEXT(".. /Session"));
			ExpectRefused(TEXT("Take"), TEXT("Session./Day"));
		});

		It(TEXT("refuses an absolute path"), [this]()
		{
			ExpectRefused(TEXT("Take"), FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()));
			ExpectRefused(TEXT("Take"), TEXT("/Session"));
			ExpectRefused(TEXT("Take"), TEXT("C:Session"));
		});

		It(TEXT("refuses a name with an embedded NUL"), [this]()
		{
			const FString Name = MakeNameWithEmbeddedNul();
			TestTrue(TEXT("NUL kept in the name"), Name.Len() > FCString::Strlen(*Name));
			ExpectRefused(Name, FString());
		});

		It(TEXT("refuses a control character in the name or path"), [this]()
		{
			ExpectRefused(TEXT("Take\t1"), FString());
			ExpectRefused(TEXT("Take"), TEXT("Session\n"));
		});

		It(TEXT("refuses a separator or reserved character in the name"), [this]()
		{
			ExpectRefused(TEXT("Session/Take"), FString());
			ExpectRefused(TEXT("Session\\Take"), FString());
			ExpectRefused(TEXT("Take:Stream"), FString());
			ExpectRefused(TEXT(".."), FString());
		});

		It(TEXT("refuses a Windows device name as the name"), [this]()
		{
			ExpectRefused(TEXT("COM1"), FString());
			ExpectRefused(TEXT("nul.take"), FString());
			ExpectAccepted(TEXT("Console"), FString());
		});

		It(TEXT("refuses an empty name"), [this]()
		{
			ExpectRefused(FString(), FString());
		});

		It(TEXT("Finish Recording Output refuses a path outside the bounce folder"), [this]()
		{
			const FString OutsideFile = FPaths::ProjectSavedDir() / TEXT("SubmixRecordingSpecOutside.wav");
			IFileManager::Get().Delete(*OutsideFile, false /* bRequireExists */, true /* bEvenReadOnly */, true /* bQuiet */);
			AddExpectedMessagePlain(TEXT("Refusing to write wav file"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			UAudioMixerBlueprintLibrary::StopRecordingOutput(nullptr, EAudioRecordingExportType::WavFile, TEXT("SubmixRecordingSpecOutside"), TEXT(".."));
			TestFalse(TEXT("File written next to the bounce folder"), IFileManager::Get().FileExists(*OutsideFile));
		});
	});

	Describe(TEXT("Wav file writer"), [this]()
	{
		It(TEXT("writes a plain name into the bounce folder"), [this]()
		{
			Audio::FSoundWavePCMWriter Writer;
			FString WrittenFile;
			TestTrue(TEXT("Write"), Writer.SynchronouslyWriteToWavFile(MakeSilentBuffer(), TEXT("SubmixRecordingSpecTake"), TEXT("SubmixRecordingSpec"), &WrittenFile));
			TestTrue(TEXT("Written under the bounce folder"), FPaths::IsUnderDirectory(WrittenFile, FPaths::ProjectSavedDir() / TEXT("BouncedWavFiles")));
			TestTrue(TEXT("File exists"), IFileManager::Get().FileExists(*WrittenFile));
			IFileManager::Get().Delete(*WrittenFile, false /* bRequireExists */, true /* bEvenReadOnly */, true /* bQuiet */);
			IFileManager::Get().DeleteDirectory(*FPaths::GetPath(WrittenFile), false /* bRequireExists */, false /* bTree */);
		});

		It(TEXT("refuses a name with an embedded NUL from any caller"), [this]()
		{
			AddExpectedMessagePlain(TEXT("contains a control character"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
			Audio::FSoundWavePCMWriter Writer;
			TestFalse(TEXT("Write"), Writer.SynchronouslyWriteToWavFile(MakeSilentBuffer(), MakeNameWithEmbeddedNul(), TEXT("SubmixRecordingSpec")));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
