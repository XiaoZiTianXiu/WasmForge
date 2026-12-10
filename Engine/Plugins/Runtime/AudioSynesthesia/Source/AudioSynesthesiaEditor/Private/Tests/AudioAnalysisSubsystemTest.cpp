// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include <limits>

#include "AssetCompilingManager.h"
#include "AssetToolsModule.h"
#include "AsyncFunctionResult/AsyncFunctionResultContext.h"
#include "Audio/AudioSpeakers.h"
#include "AudioAnalysisSubsystem.h"
#include "AudioAnalysisSubsystemTestListener.h"
#include "AudioAnalysisSubsystemTestTransformations.h"
#include "AudioEditorModule.h"
#include "AudioEditorScriptingUtils.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "Containers/Ticker.h"
#include "Editor.h"
#include "EditorSubsystem.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "IAssetTools.h"
#include "Math/RandomStream.h"
#include "Memory/SharedBuffer.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/Optional.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopedCVar.h"
#include "ObjectTools.h"
#include "Sound/SoundWave.h"
#include "Sound/SoundWaveProcedural.h"
#include "Tasks/Task.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

BEGIN_DEFINE_SPEC(
	FAudioAnalysisSubsystemSpec,
	TEXT("Audio.Editor.AudioAnalysisSubsystem"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	static constexpr int32 SampleRate = 48000;
	static constexpr float FloorDb = FAudioAnalysisReport::FloorDb;

	// The reason given for a wave whose stored audio GetImportedSoundWaveData can't parse.
	static constexpr const TCHAR* ParseFailure = TEXT("its stored audio couldn't be parsed; LogAudio has the details");

	// BS.1770: a 1 kHz sine at -20 dBFS peak reads -23.01 LUFS on one channel. The analyzer's FFT K-weighting is close
	// to the filter the standard specifies, not identical.
	static constexpr float SineAmplitude = 0.1f;
	static constexpr float SineLufs = -23.01f;
	static constexpr float LufsTolerance = 0.2f;

	// WAVEFORMATEXTENSIBLE dwChannelMask values.
	static constexpr uint32 MaskQuad = 0x33;			// FL FR BL BR
	static constexpr uint32 Mask5Point1 = 0x3F;		// FL FR FC LFE BL BR

	static inline const FString TestFolder = TEXT("/Game/AudioAnalysisSubsystemSpec");

	UAudioAnalysisSubsystem* Subsystem = nullptr;
	TArray<FString> TempFiles;
	TArray<TWeakObjectPtr<UObject>> Created;

	using FSampleFunction = TFunction<float(int32 Frame, int32 Channel)>;

	// In double: a float phase loses the exact sample values of a long sine.
	static float Sine(int32 Frame, double Frequency, float Amplitude, double PhaseRadians = 0.0)
	{
		return Amplitude * static_cast<float>(FMath::Sin(UE_DOUBLE_TWO_PI * Frequency * Frame / SampleRate + PhaseRadians));
	}

	static void AppendBytes(TArray<uint8>& Out, const void* Data, int32 NumBytes)
	{
		Out.Append(static_cast<const uint8*>(Data), NumBytes);
	}

	template<typename T>
	static void Append(TArray<uint8>& Out, T Value)
	{
		AppendBytes(Out, &Value, sizeof(T));
	}

	// A 16-bit PCM WAV file. More than two channels use WAVE_FORMAT_EXTENSIBLE with ChannelMask.
	static TArray<uint8> MakeWaveFile(int32 NumChannels, int32 NumFrames, const FSampleFunction& Sample, uint32 ChannelMask, int32 WaveSampleRate)
	{
		const bool bIsExtensible = NumChannels > 2;
		const uint32 FormatSize = bIsExtensible ? 40 : 16;
		const uint32 DataSize = NumFrames * NumChannels * sizeof(int16);
		const uint16 BlockAlign = static_cast<uint16>(NumChannels * sizeof(int16));

		TArray<uint8> Wave;
		AppendBytes(Wave, "RIFF", 4);
		Append<uint32>(Wave, 4 + (8 + FormatSize) + (8 + DataSize));
		AppendBytes(Wave, "WAVE", 4);

		AppendBytes(Wave, "fmt ", 4);
		Append<uint32>(Wave, FormatSize);
		Append<uint16>(Wave, bIsExtensible ? 0xFFFE : 1);
		Append<uint16>(Wave, static_cast<uint16>(NumChannels));
		Append<uint32>(Wave, WaveSampleRate);
		Append<uint32>(Wave, WaveSampleRate * BlockAlign);
		Append<uint16>(Wave, BlockAlign);
		Append<uint16>(Wave, 16);
		if (bIsExtensible)
		{
			Append<uint16>(Wave, 22);
			Append<uint16>(Wave, 16);
			Append<uint32>(Wave, ChannelMask);
			// KSDATAFORMAT_SUBTYPE_PCM
			static constexpr uint8 PcmSubformat[16] = { 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 };
			AppendBytes(Wave, PcmSubformat, sizeof(PcmSubformat));
		}

		AppendBytes(Wave, "data", 4);
		Append<uint32>(Wave, DataSize);
		for (int32 Frame = 0; Frame < NumFrames; ++Frame)
		{
			for (int32 Channel = 0; Channel < NumChannels; ++Channel)
			{
				Append<int16>(Wave, static_cast<int16>(FMath::Clamp(FMath::RoundToInt32(Sample(Frame, Channel) * 32768.f), -32768, 32767)));
			}
		}
		return Wave;
	}

	// Imports generated audio the way a user would, so the wave also gets the stored LUFS and peak. The importer reads
	// the name's suffix, so "_ambix" imports four channels as ambisonics.
	USoundWave* ImportWave(int32 NumChannels, float Seconds, const FSampleFunction& Sample, uint32 ChannelMask = 0, const FString& Folder = TestFolder, int32 WaveSampleRate = SampleRate, const TCHAR* NameSuffix = TEXT(""))
	{
		const FString Name = FString::Printf(TEXT("SW_AudioAnalysisSpec_%s%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short), NameSuffix);
		const FString File = FPaths::ConvertRelativePathToFull(FPaths::AutomationTransientDir() / Name + TEXT(".wav"));
		const int32 NumFrames = FMath::RoundToInt32(Seconds * WaveSampleRate);
		if (!TestTrue(TEXT("Wrote test wave"), FFileHelper::SaveArrayToFile(MakeWaveFile(NumChannels, NumFrames, Sample, ChannelMask, WaveSampleRate), *File)))
		{
			return nullptr;
		}
		TempFiles.Add(File);

		UPackage* Package = CreatePackage(*(Folder / Name));
		USoundWave* Wave = FModuleManager::LoadModuleChecked<IAudioEditorModule>("AudioEditor").ImportSoundWave(Package, Name, File);
		Created.Add(Wave);
		TestNotNull(TEXT("Imported wave"), Wave);
		return Wave;
	}

	// First-order ambisonics in AmbiX order: W, Y, Z, X.
	USoundWave* ImportAmbiXWave(float Seconds, const FSampleFunction& Sample)
	{
		USoundWave* Wave = ImportWave(4, Seconds, Sample, MaskQuad, TestFolder, SampleRate, TEXT("_ambix"));
		if (Wave)
		{
			TestTrue(TEXT("Imported as ambisonics"), static_cast<bool>(Wave->bIsAmbisonics));
		}
		return Wave;
	}

	USoundWave* ImportMonoSine(float Seconds, float Amplitude = SineAmplitude)
	{
		return ImportWave(1, Seconds, [Amplitude](int32 Frame, int32 Channel)
		{
			return Sine(Frame, 1000.f, Amplitude);
		});
	}

	// A mono wave whose stored audio is replaced with WaveFile, which the importer would have refused.
	USoundWave* ImportMonoWithStoredFile(const TArray<uint8>& WaveFile)
	{
		USoundWave* Wave = ImportMonoSine(0.5f);
		if (Wave)
		{
			Wave->RawData.UpdatePayload(FSharedBuffer::Clone(WaveFile.GetData(), WaveFile.Num()), Wave);
		}
		return Wave;
	}

	template<typename T>
	T* NewTransient()
	{
		T* Object = NewObject<T>(GetTransientPackage());
		Created.Add(Object);
		return Object;
	}

	// RaiseScriptError only reports from inside a script frame, which a direct C++ call doesn't have.
	static FString CaptureErrors(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}

	UAudioAnalysisReportsResult* Start(const TArray<USoundWave*>& Waves, const FAudioAnalysisSettings& Settings)
	{
		UAudioAnalysisReportsResult* Result = nullptr;
		const FString Raised = CaptureErrors([this, &Result, &Waves, &Settings]()
		{
			Result = Subsystem->AnalyzeSoundWaves(Waves, Settings);
		});
		TestEqual(TEXT("Raised error"), Raised, FString());
		TestNotNull(TEXT("Result"), Result);
		return Result;
	}

	// Calls OnComplete with the completed result, then Done.
	template<typename ResultType, typename CallableType>
	static void WhenComplete(ResultType* Result, const FDoneDelegate& Done, CallableType&& OnComplete)
	{
		if (!Result)
		{
			Done.Execute();
			return;
		}

		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[StrongResult = TStrongObjectPtr<ResultType>(Result), Done, OnComplete = TFunction<void(ResultType&)>(Forward<CallableType>(OnComplete))](float)
			{
				if (!StrongResult->bIsComplete)
				{
					return true;
				}
				OnComplete(*StrongResult);
				Done.Execute();
				return false;
			}));
	}

	// Analyzes Waves and calls Check with the reports, failing if the call raised or the result has an error.
	void Analyze(const TArray<USoundWave*>& Waves, const FAudioAnalysisSettings& Settings, const FDoneDelegate& Done, TFunction<void(const TArray<FAudioAnalysisReport>&)>&& Check)
	{
		WhenComplete(Start(Waves, Settings), Done, [this, Expected = Waves.Num(), Check = MoveTemp(Check)](UAudioAnalysisReportsResult& Result)
		{
			TestEqual(TEXT("Result error"), Result.Error, FString());
			if (TestEqual(TEXT("Number of reports"), Result.Value.Num(), Expected))
			{
				Check(Result.Value);
			}
		});
	}

	void AnalyzeOne(USoundWave* Wave, const FAudioAnalysisSettings& Settings, const FDoneDelegate& Done, TFunction<void(const FAudioAnalysisReport&)>&& Check)
	{
		if (!Wave)
		{
			Done.Execute();
			return;
		}
		Analyze({ Wave }, Settings, Done, [Check = MoveTemp(Check)](const TArray<FAudioAnalysisReport>& Reports)
		{
			Check(Reports[0]);
		});
	}

	void ExpectRaise(const TArray<USoundWave*>& Waves, const FAudioAnalysisSettings& Settings, const TArray<FString>& Expected)
	{
		AddExpectedMessagePlain(Expected[0], ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		UAudioAnalysisReportsResult* Result = nullptr;
		const FString Raised = CaptureErrors([this, &Result, &Waves, &Settings]()
		{
			Result = Subsystem->AnalyzeSoundWaves(Waves, Settings);
		});
		TestNull(TEXT("Result"), Result);
		for (const FString& Part : Expected)
		{
			TestTrue(FString::Printf(TEXT("'%s' contains '%s'"), *Raised, *Part), Raised.Contains(Part));
		}
	}

	void ExpectFloor(const TCHAR* What, float Value)
	{
		TestEqual(What, Value, FloorDb, 0.f);
	}

	void ExpectSilentChannel(const FAudioChannelAnalysis& Channel)
	{
		const FString Name = Channel.ChannelName.ToString();
		ExpectFloor(*(Name + TEXT(" integrated loudness")), Channel.IntegratedLoudnessLufs);
		ExpectFloor(*(Name + TEXT(" sample peak")), Channel.SamplePeakDb);
		ExpectFloor(*(Name + TEXT(" true peak")), Channel.TruePeakDb);
		ExpectFloor(*(Name + TEXT(" RMS")), Channel.RmsDb);
	}

	static constexpr float FrameSeconds = 1.f / SampleRate;

	// Uniform noise, the same for the same seed. Unlike a tone it correlates with itself at one offset only.
	static TArray<float> MakeNoise(int32 NumFrames, int32 Seed, float Amplitude = 0.25f)
	{
		FRandomStream Random(Seed);
		TArray<float> Noise;
		Noise.SetNumUninitialized(NumFrames);
		for (float& Sample : Noise)
		{
			Sample = Random.FRandRange(-Amplitude, Amplitude);
		}
		return Noise;
	}

	USoundWave* ImportSamples(TArray<float> Samples)
	{
		const float Seconds = static_cast<float>(Samples.Num()) / SampleRate;
		return ImportWave(1, Seconds, [Samples = MoveTemp(Samples)](int32 Frame, int32 Channel)
		{
			return Samples.IsValidIndex(Frame) ? Samples[Frame] : 0.f;
		});
	}

	UAudioDifferenceResult* StartDifference(USoundWave* Reference, USoundWave* Other, const FAudioDifferenceSettings& Settings)
	{
		UAudioDifferenceResult* Result = nullptr;
		const FString Raised = CaptureErrors([this, &Result, Reference, Other, &Settings]()
		{
			Result = Subsystem->AnalyzeSoundWaveDifference(Reference, Other, Settings);
		});
		TestEqual(TEXT("Raised error"), Raised, FString());
		TestNotNull(TEXT("Result"), Result);
		return Result;
	}

	// Compares the waves and calls Check with the report, failing if the call raised or the result has an error.
	void Compare(USoundWave* Reference, USoundWave* Other, const FAudioDifferenceSettings& Settings, const FDoneDelegate& Done, TFunction<void(const FAudioDifferenceReport&)>&& Check)
	{
		if (!Reference || !Other)
		{
			Done.Execute();
			return;
		}
		WhenComplete(StartDifference(Reference, Other, Settings), Done, [this, Check = MoveTemp(Check)](UAudioDifferenceResult& Result)
		{
			if (TestEqual(TEXT("Result error"), Result.Error, FString()))
			{
				Check(Result.Value);
			}
		});
	}

	// Compares the waves and expects the result to fail with Expected.
	void ExpectDifferenceFailure(USoundWave* Reference, USoundWave* Other, const FDoneDelegate& Done, const FString& Expected)
	{
		if (!Reference || !Other)
		{
			Done.Execute();
			return;
		}
		WhenComplete(StartDifference(Reference, Other, FAudioDifferenceSettings()), Done, [this, Expected](UAudioDifferenceResult& Result)
		{
			TestEqual(TEXT("Result error"), Result.Error, Expected);
			TestNull(TEXT("No report"), Result.Value.Reference.Get());
		});
	}

	void ExpectDifferenceRaise(USoundWave* Reference, USoundWave* Other, const FAudioDifferenceSettings& Settings, const TArray<FString>& Expected)
	{
		AddExpectedMessagePlain(Expected[0], ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		UAudioDifferenceResult* Result = nullptr;
		const FString Raised = CaptureErrors([this, &Result, Reference, Other, &Settings]()
		{
			Result = Subsystem->AnalyzeSoundWaveDifference(Reference, Other, Settings);
		});
		TestNull(TEXT("Result"), Result);
		for (const FString& Part : Expected)
		{
			TestTrue(FString::Printf(TEXT("'%s' contains '%s'"), *Raised, *Part), Raised.Contains(Part));
		}
	}

	void ExpectNoDifference(const FAudioDifferenceReport& Report)
	{
		ExpectFloor(TEXT("Max difference"), Report.MaxDifferenceDb);
		ExpectFloor(TEXT("Residual RMS"), Report.ResidualRmsDb);
		ExpectFloor(TEXT("Residual relative to the reference"), Report.ResidualRelativeDb);
		TestTrue(TEXT("No difference regions"), Report.DifferenceRegions.IsEmpty());
		for (const FAudioChannelDifference& Channel : Report.Channels)
		{
			ExpectFloor(*(Channel.ChannelName.ToString() + TEXT(" max difference")), Channel.MaxDifferenceDb);
			TestTrue(*(Channel.ChannelName.ToString() + TEXT(" has no difference regions")), Channel.DifferenceRegions.IsEmpty());
		}
	}

	void ExpectRegion(const FAudioDifferenceRegion& Region, float StartSeconds, float EndSeconds)
	{
		// Two frames either way: the frames at the edges can land on a zero crossing.
		TestEqual(TEXT("Region start"), Region.StartSeconds, StartSeconds, 2.f * FrameSeconds + 1e-6f);
		TestEqual(TEXT("Region end"), Region.EndSeconds, EndSeconds, 2.f * FrameSeconds + 1e-6f);
	}

END_DEFINE_SPEC(FAudioAnalysisSubsystemSpec)

void FAudioAnalysisSubsystemSpec::Define()
{
	BeforeEach([this]()
	{
		Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAudioAnalysisSubsystem>() : nullptr;
		TestNotNull(TEXT("Subsystem"), Subsystem);
	});

	AfterEach([this]()
	{
		TArray<UObject*> ToDelete;
		for (const TWeakObjectPtr<UObject>& Object : Created)
		{
			if (UObject* Live = Object.Get())
			{
				if (Live->IsAsset())
				{
					ToDelete.Add(Live);
				}
				else
				{
					Live->MarkAsGarbage();
				}
			}
		}
		// Deleting a wave races its async cook if that's still running, which the synchronous cases leave no time for.
		FAssetCompilingManager::Get().FinishCompilationForObjects(ToDelete);
		ObjectTools::ForceDeleteObjects(ToDelete, false /* bShowConfirmation */);
		Created.Reset();

		for (const FString& File : TempFiles)
		{
			IFileManager::Get().Delete(*File);
		}
		TempFiles.Reset();
	});

	Describe(TEXT("AnalyzeSoundWaves"), [this]()
	{
		LatentIt(TEXT("measures a 1 kHz sine at -20 dBFS"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Wave = ImportMonoSine(2.f);
			AnalyzeOne(Wave, FAudioAnalysisSettings(), Done, [this, Wave](const FAudioAnalysisReport& Report)
			{
				TestEqual(TEXT("Sound"), Report.Sound.Get(), static_cast<USoundBase*>(Wave));
				TestFalse(TEXT("Rendered"), Report.bRendered);
				TestEqual(TEXT("Sample rate"), Report.SampleRate, SampleRate);
				TestEqual(TEXT("Channels"), Report.NumChannels, 1);
				TestEqual(TEXT("Frames"), Report.NumFrames, 2 * SampleRate);
				TestEqual(TEXT("Duration"), Report.DurationSeconds, 2.f, 1e-4f);

				TestEqual(TEXT("Integrated loudness"), Report.IntegratedLoudnessLufs, SineLufs, LufsTolerance);
				TestEqual(TEXT("Integrated loudness matches the stored LUFS"), Report.IntegratedLoudnessLufs, Wave->LUFS, 1e-4f);
				TestEqual(TEXT("Ungated loudness"), Report.UngatedLoudnessLufs, SineLufs, LufsTolerance);
				TestEqual(TEXT("Max momentary loudness"), Report.MaxMomentaryLoudnessLufs, SineLufs, LufsTolerance);
				TestEqual(TEXT("Max short-term loudness of a sound under 3 s"), Report.MaxShortTermLoudnessLufs, Report.UngatedLoudnessLufs, 0.f);
				TestEqual(TEXT("Loudness range when not asked"), Report.LoudnessRangeLu, 0.f, 0.f);

				TestEqual(TEXT("Sample peak"), Report.SamplePeakDb, -20.f, 0.01f);
				TestEqual(TEXT("Sample peak matches the stored peak"), Report.SamplePeakDb, Wave->SamplePeakDB, 1e-4f);
				TestEqual(TEXT("True peak"), Report.TruePeakDb, -20.f, 0.1f);
				TestTrue(TEXT("True peak is at least the sample peak"), Report.TruePeakDb >= Report.SamplePeakDb);
				TestEqual(TEXT("RMS"), Report.RmsDb, -23.01f, 0.05f);

				TestFalse(TEXT("Silent"), Report.bIsSilent);
				TestTrue(TEXT("Leading silence"), Report.LeadingSilenceSeconds < 0.001f);
				TestTrue(TEXT("Trailing silence"), Report.TrailingSilenceSeconds < 0.001f);
				TestEqual(TEXT("Correlation of a mono sound"), Report.ChannelCorrelation, 0.f, 0.f);
				ExpectFloor(TEXT("Side to mid of a mono sound"), Report.SideToMidDb);

				TestTrue(TEXT("No onsets when not asked"), Report.OnsetTimesSeconds.IsEmpty() && Report.OnsetStrengths.IsEmpty());
				TestTrue(TEXT("No loudness curve when not asked"), Report.LoudnessCurve.IsEmpty());

				if (TestEqual(TEXT("Channel reports"), Report.Channels.Num(), 1))
				{
					const FAudioChannelAnalysis& Channel = Report.Channels[0];
					TestEqual(TEXT("Channel name"), Channel.ChannelName, FName(TEXT("Mono")));
					TestEqual(TEXT("Channel loudness"), Channel.IntegratedLoudnessLufs, Report.IntegratedLoudnessLufs, 1e-4f);
					TestEqual(TEXT("Channel sample peak"), Channel.SamplePeakDb, Report.SamplePeakDb, 0.f);
					TestEqual(TEXT("Channel true peak"), Channel.TruePeakDb, Report.TruePeakDb, 0.f);
					TestEqual(TEXT("Channel RMS"), Channel.RmsDb, Report.RmsDb, 1e-4f);
					TestEqual(TEXT("Channel DC offset"), Channel.DcOffset, 0.f, 1e-4f);
				}
			});
		});

		LatentIt(TEXT("measures after the transformations, as AnalyzeLoudness does"), [this](const FDoneDelegate& Done)
		{
			constexpr float GainDb = 6.f;
			USoundWave* Wave = ImportMonoSine(2.f);
			if (!Wave)
			{
				Done.Execute();
				return;
			}
			UAudioAnalysisSubsystemTestGain* Gain = NewObject<UAudioAnalysisSubsystemTestGain>(Wave);
			Gain->GainDb = GainDb;
			Wave->Transformations.Add(Gain);

			// UWaveformEditorSubsystem is in the WaveformEditor plugin, which depends on this one, so it's called by name.
			UClass* WaveformEditorSubsystemClass = FindObject<UClass>(nullptr, TEXT("/Script/WaveformEditor.WaveformEditorSubsystem"));
			UEditorSubsystem* WaveformEditorSubsystem = WaveformEditorSubsystemClass ? GEditor->GetEditorSubsystemBase(WaveformEditorSubsystemClass) : nullptr;
			UFunction* AnalyzeLoudness = WaveformEditorSubsystem ? WaveformEditorSubsystem->FindFunction(TEXT("AnalyzeLoudness")) : nullptr;
			if (TestNotNull(TEXT("UWaveformEditorSubsystem::AnalyzeLoudness"), AnalyzeLoudness))
			{
				struct
				{
					USoundWave* SoundWave = nullptr;
				} Params{ Wave };
				WaveformEditorSubsystem->ProcessEvent(AnalyzeLoudness, &Params);
			}

			AnalyzeOne(Wave, FAudioAnalysisSettings(), Done, [this, Wave](const FAudioAnalysisReport& Report)
			{
				TestEqual(TEXT("Integrated loudness"), Report.IntegratedLoudnessLufs, SineLufs + GainDb, LufsTolerance);
				TestEqual(TEXT("Sample peak"), Report.SamplePeakDb, -20.f + GainDb, 0.01f);
				TestEqual(TEXT("Integrated loudness matches what AnalyzeLoudness stored"), Report.IntegratedLoudnessLufs, Wave->LUFS, 1e-4f);
				TestEqual(TEXT("Sample peak matches what AnalyzeLoudness stored"), Report.SamplePeakDb, Wave->SamplePeakDB, 1e-4f);
			});
		});

		LatentIt(TEXT("fails the result naming a wave with fewer channels of data than it declares"), [this](const FDoneDelegate& Done)
		{
			// Four channels of data claiming six: the imported audio reads back at a six-channel stride with four channels listed.
			USoundWave* Damaged = ImportWave(4, 0.5f, [](int32 Frame, int32 Channel)
			{
				return Sine(Frame, 1000.f, SineAmplitude);
			}, MaskQuad);
			if (!Damaged)
			{
				Done.Execute();
				return;
			}
			Damaged->NumChannels = 6;

			WhenComplete(Start({ Damaged }, FAudioAnalysisSettings()), Done, [this, Damaged](UAudioAnalysisReportsResult& Result)
			{
				const FString Expected = FString::Printf(TEXT("AnalyzeSoundWaves: couldn't read the imported audio of '%s' (only 4 of its 6 channels have data)"),
					*UE::Audio::EditorScripting::ToDisplayPath(Damaged));
				TestEqual(TEXT("Result error"), Result.Error, Expected);
				TestTrue(TEXT("No reports"), Result.Value.IsEmpty());
			});
		});

		LatentIt(TEXT("fails the result naming a wave whose stored sample rate is 0"), [this](const FDoneDelegate& Done)
		{
			const TArray<uint8> ZeroRate = MakeWaveFile(1, 480, [](int32 Frame, int32 Channel)
			{
				return Sine(Frame, 1000.f, SineAmplitude);
			}, 0, 0);
			USoundWave* Damaged = ImportMonoWithStoredFile(ZeroRate);
			if (!Damaged)
			{
				Done.Execute();
				return;
			}

			WhenComplete(Start({ Damaged }, FAudioAnalysisSettings()), Done, [this, Damaged](UAudioAnalysisReportsResult& Result)
			{
				const FString Expected = FString::Printf(TEXT("AnalyzeSoundWaves: couldn't read the imported audio of '%s' (its stored sample rate is 0)"),
					*UE::Audio::EditorScripting::ToDisplayPath(Damaged));
				TestEqual(TEXT("Result error"), Result.Error, Expected);
			});
		});

		LatentIt(TEXT("fails the result naming a wave whose stored audio is shorter than one frame"), [this](const FDoneDelegate& Done)
		{
			const TArray<uint8> Empty = MakeWaveFile(1, 0, [](int32 Frame, int32 Channel)
			{
				return 0.f;
			}, 0, SampleRate);
			USoundWave* Damaged = ImportMonoWithStoredFile(Empty);
			if (!Damaged)
			{
				Done.Execute();
				return;
			}

			WhenComplete(Start({ Damaged }, FAudioAnalysisSettings()), Done, [this, Damaged](UAudioAnalysisReportsResult& Result)
			{
				const FString Expected = FString::Printf(TEXT("AnalyzeSoundWaves: couldn't read the imported audio of '%s' (its stored audio is shorter than one frame)"),
					*UE::Audio::EditorScripting::ToDisplayPath(Damaged));
				TestEqual(TEXT("Result error"), Result.Error, Expected);
			});
		});

		LatentIt(TEXT("fails the result naming a wave whose transformations change its channel count"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Good = ImportMonoSine(0.5f);
			USoundWave* Changed = ImportWave(2, 0.5f, [](int32 Frame, int32 Channel)
			{
				return Sine(Frame, 1000.f, SineAmplitude);
			});
			if (!Good || !Changed)
			{
				Done.Execute();
				return;
			}
			Changed->Transformations.Add(NewObject<UAudioAnalysisSubsystemTestKeepFirstChannel>(Changed));

			WhenComplete(Start({ Good, Changed }, FAudioAnalysisSettings()), Done, [this, Changed](UAudioAnalysisReportsResult& Result)
			{
				const FString Expected = FString::Printf(
					TEXT("AnalyzeSoundWaves: the transformations of '%s' change the sample rate or channel count, which the cook doesn't support"),
					*UE::Audio::EditorScripting::ToDisplayPath(Changed));
				TestEqual(TEXT("Result error"), Result.Error, Expected);
				TestTrue(TEXT("No reports"), Result.Value.IsEmpty());
			});
		});

		LatentIt(TEXT("puts the true peak of a 45 degree fs/4 sine 3 dB over its sample peak"), [this](const FDoneDelegate& Done)
		{
			// Every sample lands at +-0.707 of the amplitude; the peaks fall halfway between samples.
			USoundWave* Wave = ImportWave(1, 1.f, [](int32 Frame, int32 Channel)
			{
				return Sine(Frame, SampleRate / 4.0, 0.5f, UE_DOUBLE_PI / 4.0);
			});
			AnalyzeOne(Wave, FAudioAnalysisSettings(), Done, [this](const FAudioAnalysisReport& Report)
			{
				TestEqual(TEXT("Sample peak"), Report.SamplePeakDb, -9.03f, 0.01f);
				TestEqual(TEXT("True peak"), Report.TruePeakDb, -6.02f, 0.3f);
			});
		});

		LatentIt(TEXT("measures a DC offset"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Wave = ImportWave(1, 1.f, [](int32 Frame, int32 Channel)
			{
				return 0.25f;
			});
			AnalyzeOne(Wave, FAudioAnalysisSettings(), Done, [this](const FAudioAnalysisReport& Report)
			{
				if (TestEqual(TEXT("Channel reports"), Report.Channels.Num(), 1))
				{
					TestEqual(TEXT("DC offset"), Report.Channels[0].DcOffset, 0.25f, 1e-4f);
				}
				TestEqual(TEXT("RMS"), Report.RmsDb, -12.04f, 0.01f);
				ExpectFloor(TEXT("Loop seam of a constant"), Report.LoopSeamJumpDb);
			});
		});

		LatentIt(TEXT("gives digital silence the floor value, not NaN or -inf"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Wave = ImportWave(2, 1.f, [](int32 Frame, int32 Channel)
			{
				return 0.f;
			});
			FAudioAnalysisSettings Settings;
			Settings.bAnalyzeLoudnessCurve = true;
			Settings.bAnalyzeLoudnessRange = true;
			AnalyzeOne(Wave, Settings, Done, [this](const FAudioAnalysisReport& Report)
			{
				TestTrue(TEXT("Silent"), Report.bIsSilent);
				TestEqual(TEXT("Leading silence"), Report.LeadingSilenceSeconds, Report.DurationSeconds, 0.f);
				TestEqual(TEXT("Trailing silence"), Report.TrailingSilenceSeconds, Report.DurationSeconds, 0.f);
				ExpectFloor(TEXT("Integrated loudness"), Report.IntegratedLoudnessLufs);
				ExpectFloor(TEXT("Ungated loudness"), Report.UngatedLoudnessLufs);
				ExpectFloor(TEXT("Max momentary loudness"), Report.MaxMomentaryLoudnessLufs);
				ExpectFloor(TEXT("Max short-term loudness"), Report.MaxShortTermLoudnessLufs);
				TestEqual(TEXT("Loudness range"), Report.LoudnessRangeLu, 0.f, 0.f);
				ExpectFloor(TEXT("Sample peak"), Report.SamplePeakDb);
				ExpectFloor(TEXT("True peak"), Report.TruePeakDb);
				ExpectFloor(TEXT("RMS"), Report.RmsDb);
				ExpectFloor(TEXT("Loop seam"), Report.LoopSeamJumpDb);
				ExpectFloor(TEXT("Side to mid"), Report.SideToMidDb);
				TestEqual(TEXT("Correlation"), Report.ChannelCorrelation, 0.f, 0.f);
				for (const FAudioChannelAnalysis& Channel : Report.Channels)
				{
					ExpectSilentChannel(Channel);
				}
				TestFalse(TEXT("Loudness curve has points"), Report.LoudnessCurve.IsEmpty());
				for (const FAudioLoudnessCurvePoint& Point : Report.LoudnessCurve)
				{
					ExpectFloor(TEXT("Curve momentary loudness"), Point.MomentaryLufs);
					ExpectFloor(TEXT("Curve short-term loudness"), Point.ShortTermLufs);
				}
			});
		});

		LatentIt(TEXT("reads identical channels as fake stereo"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Wave = ImportWave(2, 1.f, [](int32 Frame, int32 Channel)
			{
				return Sine(Frame, 1000.f, SineAmplitude);
			});
			AnalyzeOne(Wave, FAudioAnalysisSettings(), Done, [this](const FAudioAnalysisReport& Report)
			{
				TestEqual(TEXT("Correlation"), Report.ChannelCorrelation, 1.f, 1e-4f);
				ExpectFloor(TEXT("Side to mid"), Report.SideToMidDb);
				// Two equal channels add 3 dB over one.
				TestEqual(TEXT("Integrated loudness"), Report.IntegratedLoudnessLufs, SineLufs + 3.01f, LufsTolerance);
				if (TestEqual(TEXT("Channel reports"), Report.Channels.Num(), 2))
				{
					TestEqual(TEXT("Left name"), Report.Channels[0].ChannelName, FName(TEXT("FrontLeft")));
					TestEqual(TEXT("Right name"), Report.Channels[1].ChannelName, FName(TEXT("FrontRight")));
				}
			});
		});

		LatentIt(TEXT("reads opposite channels as all side"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Wave = ImportWave(2, 1.f, [](int32 Frame, int32 Channel)
			{
				// On the 16-bit grid first, so the stored right channel is exactly minus the left.
				const float Quantized = FMath::RoundToFloat(Sine(Frame, 1000.f, SineAmplitude) * 32768.f) / 32768.f;
				return Channel == 0 ? Quantized : -Quantized;
			});
			AnalyzeOne(Wave, FAudioAnalysisSettings(), Done, [this](const FAudioAnalysisReport& Report)
			{
				TestEqual(TEXT("Correlation"), Report.ChannelCorrelation, -1.f, 1e-4f);
				TestEqual(TEXT("Side to mid"), Report.SideToMidDb, -FloorDb, 0.f);
			});
		});

		LatentIt(TEXT("measures each channel of a six-channel sound"), [this](const FDoneDelegate& Done)
		{
			constexpr int32 CenterChannel = 2;
			USoundWave* Wave = ImportWave(6, 1.f, [](int32 Frame, int32 Channel)
			{
				return Channel == CenterChannel ? Sine(Frame, 1000.f, SineAmplitude) : 0.f;
			}, Mask5Point1);
			AnalyzeOne(Wave, FAudioAnalysisSettings(), Done, [this, Wave](const FAudioAnalysisReport& Report)
			{
				const TArray<FName> ExpectedNames = { TEXT("FrontLeft"), TEXT("FrontRight"), TEXT("FrontCenter"), TEXT("LowFrequency"), TEXT("SideLeft"), TEXT("SideRight") };
				if (!TestEqual(TEXT("Channel reports"), Report.Channels.Num(), ExpectedNames.Num()))
				{
					return;
				}
				for (int32 Channel = 0; Channel < ExpectedNames.Num(); ++Channel)
				{
					TestEqual(FString::Printf(TEXT("Channel %d name"), Channel), Report.Channels[Channel].ChannelName, ExpectedNames[Channel]);
					if (Channel != CenterChannel)
					{
						ExpectSilentChannel(Report.Channels[Channel]);
					}
				}
				TestEqual(TEXT("Center loudness"), Report.Channels[CenterChannel].IntegratedLoudnessLufs, SineLufs, LufsTolerance);
				TestEqual(TEXT("Center sample peak"), Report.Channels[CenterChannel].SamplePeakDb, -20.f, 0.01f);
				TestEqual(TEXT("Center weighs 1"), Report.IntegratedLoudnessLufs, Report.Channels[CenterChannel].IntegratedLoudnessLufs, 0.01f);
				TestEqual(TEXT("Integrated loudness matches the stored LUFS"), Report.IntegratedLoudnessLufs, Wave->LUFS, 1e-4f);
			});
		});

		LatentIt(TEXT("weighs quad surround channels as surrounds, not as center and LFE"), [this](const FDoneDelegate& Done)
		{
			// Quad imports as FrontLeft, FrontRight, LeftSurround, RightSurround. The mixer's channel order would weigh
			// the fourth channel as LFE, which BS.1770 ignores.
			constexpr int32 RightSurroundChannel = 3;
			const FScopedCVar<bool> WeightBySourceLayout(TEXT("au.Loudness.WeightChannelsBySourceLayout"), true);
			USoundWave* Wave = ImportWave(4, 1.f, [](int32 Frame, int32 Channel)
			{
				return Channel == RightSurroundChannel ? Sine(Frame, 1000.f, SineAmplitude) : 0.f;
			}, MaskQuad);
			AnalyzeOne(Wave, FAudioAnalysisSettings(), Done, [this, Wave](const FAudioAnalysisReport& Report)
			{
				if (!TestEqual(TEXT("Channel reports"), Report.Channels.Num(), 4))
				{
					return;
				}
				const FAudioChannelAnalysis& Surround = Report.Channels[RightSurroundChannel];
				TestEqual(TEXT("Surround name"), Surround.ChannelName, FName(TEXT("SideRight")));
				TestEqual(TEXT("Surround loudness"), Surround.IntegratedLoudnessLufs, SineLufs, LufsTolerance);
				// BS.1770 weighs surrounds by 1.41, +1.5 dB.
				TestEqual(TEXT("Surround weighs 1.41"), Report.IntegratedLoudnessLufs, Surround.IntegratedLoudnessLufs + 1.505f, 0.01f);
				TestEqual(TEXT("Ungated loudness"), Report.UngatedLoudnessLufs, Surround.IntegratedLoudnessLufs + 1.505f, 0.05f);
				TestEqual(TEXT("Integrated loudness matches the stored LUFS"), Report.IntegratedLoudnessLufs, Wave->LUFS, 1e-4f);
			});
		});

		LatentIt(TEXT("still weighs quad surround channels as surrounds with the source layout killswitch off"), [this](const FDoneDelegate& Done)
		{
			// The killswitch only restores the old stored LUFS, which weighed the fourth channel as LFE.
			constexpr int32 RightSurroundChannel = 3;
			// Held until the analysis is done, so the report is made with the killswitch off too.
			const TSharedRef<TOptional<FScopedCVar<bool>>> WeightBySourceLayout = MakeShared<TOptional<FScopedCVar<bool>>>();
			WeightBySourceLayout->Emplace(TEXT("au.Loudness.WeightChannelsBySourceLayout"), false);
			const FDoneDelegate DoneAndRestore = FDoneDelegate::CreateLambda([Done, WeightBySourceLayout]()
			{
				WeightBySourceLayout->Reset();
				Done.Execute();
			});
			USoundWave* Wave = ImportWave(4, 1.f, [](int32 Frame, int32 Channel)
			{
				return Channel == RightSurroundChannel ? Sine(Frame, 1000.f, SineAmplitude) : 0.f;
			}, MaskQuad);
			AnalyzeOne(Wave, FAudioAnalysisSettings(), DoneAndRestore, [this, Wave](const FAudioAnalysisReport& Report)
			{
				if (!TestEqual(TEXT("Channel reports"), Report.Channels.Num(), 4))
				{
					return;
				}
				const FAudioChannelAnalysis& Surround = Report.Channels[RightSurroundChannel];
				TestEqual(TEXT("Surround weighs 1.41"), Report.IntegratedLoudnessLufs, Surround.IntegratedLoudnessLufs + 1.505f, 0.01f);
				TestTrue(TEXT("The stored LUFS gives the surround no weight"), Wave->LUFS == -std::numeric_limits<float>::infinity());
			});
		});

		LatentIt(TEXT("measures an ambisonic sound on W alone, wherever the sound is"), [this](const FDoneDelegate& Done)
		{
			const FScopedCVar<bool> WeightBySourceLayout(TEXT("au.Loudness.WeightChannelsBySourceLayout"), true);
			// A sound straight ahead, to the left or overhead has the same signal in W and in X, Y or Z.
			TArray<USoundWave*> Waves;
			for (const int32 DirectionChannel : { 3, 1, 2 })
			{
				Waves.Add(ImportAmbiXWave(1.f, [DirectionChannel](int32 Frame, int32 Channel)
				{
					return Channel == 0 || Channel == DirectionChannel ? Sine(Frame, 1000.f, SineAmplitude) : 0.f;
				}));
			}
			if (Waves.Contains(nullptr))
			{
				Done.Execute();
				return;
			}
			Analyze(Waves, FAudioAnalysisSettings(), Done, [this, Waves](const TArray<FAudioAnalysisReport>& Reports)
			{
				const TArray<FName> ExpectedNames = { TEXT("W"), TEXT("Y"), TEXT("Z"), TEXT("X") };
				for (int32 WaveIndex = 0; WaveIndex < Reports.Num(); ++WaveIndex)
				{
					const FAudioAnalysisReport& Report = Reports[WaveIndex];
					if (!TestEqual(TEXT("Channel reports"), Report.Channels.Num(), ExpectedNames.Num()))
					{
						continue;
					}
					for (int32 Channel = 0; Channel < ExpectedNames.Num(); ++Channel)
					{
						TestEqual(FString::Printf(TEXT("Wave %d channel %d name"), WaveIndex, Channel), Report.Channels[Channel].ChannelName, ExpectedNames[Channel]);
					}
					TestEqual(FString::Printf(TEXT("Wave %d integrated loudness"), WaveIndex), Report.IntegratedLoudnessLufs, SineLufs, LufsTolerance);
					TestEqual(FString::Printf(TEXT("Wave %d weighs W alone"), WaveIndex), Report.IntegratedLoudnessLufs, Report.Channels[0].IntegratedLoudnessLufs, 0.01f);
					TestEqual(FString::Printf(TEXT("Wave %d integrated loudness matches the stored LUFS"), WaveIndex), Report.IntegratedLoudnessLufs, Waves[WaveIndex]->LUFS, 1e-4f);
				}
			});
		});

		LatentIt(TEXT("still measures an ambisonic sound on W alone with the source layout killswitch off"), [this](const FDoneDelegate& Done)
		{
			// Held until the analysis is done, so the report is made with the killswitch off too.
			const TSharedRef<TOptional<FScopedCVar<bool>>> WeightBySourceLayout = MakeShared<TOptional<FScopedCVar<bool>>>();
			WeightBySourceLayout->Emplace(TEXT("au.Loudness.WeightChannelsBySourceLayout"), false);
			const FDoneDelegate DoneAndRestore = FDoneDelegate::CreateLambda([Done, WeightBySourceLayout]()
			{
				WeightBySourceLayout->Reset();
				Done.Execute();
			});
			// A sound to the left: the same signal in W and Y.
			USoundWave* Wave = ImportAmbiXWave(1.f, [](int32 Frame, int32 Channel)
			{
				return Channel <= 1 ? Sine(Frame, 1000.f, SineAmplitude) : 0.f;
			});
			AnalyzeOne(Wave, FAudioAnalysisSettings(), DoneAndRestore, [this, Wave](const FAudioAnalysisReport& Report)
			{
				if (!TestEqual(TEXT("Channel reports"), Report.Channels.Num(), 4))
				{
					return;
				}
				TestEqual(TEXT("Weighs W alone"), Report.IntegratedLoudnessLufs, Report.Channels[0].IntegratedLoudnessLufs, 0.01f);
				// The mixer's channel order weighs the front left and front right slots, W and Y, by 1 each.
				TestEqual(TEXT("The stored LUFS weighs W and Y"), Wave->LUFS, Report.IntegratedLoudnessLufs + 3.01f, 0.05f);
			});
		});

		LatentIt(TEXT("tells a clean loop from one with a click at the seam"), [this](const FDoneDelegate& Done)
		{
			// Exactly 1000 cycles, so the last frame leads smoothly back into the first.
			USoundWave* Clean = ImportMonoSine(1.f);
			// A quarter cycle more ends at the crest, a full-amplitude step away from the first frame.
			USoundWave* Click = ImportWave(1, 1.f + 0.25f / 1000.f, [](int32 Frame, int32 Channel)
			{
				return Sine(Frame, 1000.f, SineAmplitude);
			});
			if (!Clean || !Click)
			{
				Done.Execute();
				return;
			}
			Analyze({ Clean, Click }, FAudioAnalysisSettings(), Done, [this](const TArray<FAudioAnalysisReport>& Reports)
			{
				// A sine's step at a zero crossing is sqrt(2) times its RMS step.
				TestEqual(TEXT("Clean loop"), Reports[0].LoopSeamJumpDb, 3.01f, 0.5f);
				TestTrue(FString::Printf(TEXT("Click (%.1f dB) is over 15 dB"), Reports[1].LoopSeamJumpDb), Reports[1].LoopSeamJumpDb > 15.f);
			});
		});

		LatentIt(TEXT("gives a one-shot under 400 ms an ungated loudness only"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Wave = ImportMonoSine(0.2f);
			AnalyzeOne(Wave, FAudioAnalysisSettings(), Done, [this](const FAudioAnalysisReport& Report)
			{
				ExpectFloor(TEXT("Integrated loudness"), Report.IntegratedLoudnessLufs);
				ExpectFloor(TEXT("Max momentary loudness"), Report.MaxMomentaryLoudnessLufs);
				TestEqual(TEXT("Ungated loudness"), Report.UngatedLoudnessLufs, SineLufs, 0.3f);
				TestEqual(TEXT("Max short-term loudness"), Report.MaxShortTermLoudnessLufs, Report.UngatedLoudnessLufs, 0.f);
				TestEqual(TEXT("Sample peak"), Report.SamplePeakDb, -20.f, 0.01f);
			});
		});

		LatentIt(TEXT("measures leading and trailing silence"), [this](const FDoneDelegate& Done)
		{
			const int32 SoundStart = SampleRate / 4;
			const int32 SoundEnd = SampleRate * 3 / 4;
			USoundWave* Wave = ImportWave(1, 1.f, [SoundStart, SoundEnd](int32 Frame, int32 Channel)
			{
				// Starts at the crest so the first sound frame is above the threshold.
				return (Frame >= SoundStart && Frame < SoundEnd) ? Sine(Frame - SoundStart, 1000.f, SineAmplitude, UE_DOUBLE_HALF_PI) : 0.f;
			});
			AnalyzeOne(Wave, FAudioAnalysisSettings(), Done, [this](const FAudioAnalysisReport& Report)
			{
				TestFalse(TEXT("Silent"), Report.bIsSilent);
				TestEqual(TEXT("Leading silence"), Report.LeadingSilenceSeconds, 0.25f, 0.001f);
				TestEqual(TEXT("Trailing silence"), Report.TrailingSilenceSeconds, 0.25f, 0.001f);
			});
		});

		LatentIt(TEXT("fills the loudness curve at the asked interval"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Wave = ImportMonoSine(2.f);
			FAudioAnalysisSettings Settings;
			Settings.bAnalyzeLoudnessCurve = true;
			Settings.LoudnessCurveIntervalSeconds = 0.5f;
			AnalyzeOne(Wave, Settings, Done, [this](const FAudioAnalysisReport& Report)
			{
				if (!TestTrue(TEXT("Curve has several points"), Report.LoudnessCurve.Num() >= 3))
				{
					return;
				}
				for (int32 Index = 1; Index < Report.LoudnessCurve.Num(); ++Index)
				{
					TestEqual(TEXT("Point spacing"), Report.LoudnessCurve[Index].TimeSeconds - Report.LoudnessCurve[Index - 1].TimeSeconds, 0.5f, 0.01f);
					TestEqual(TEXT("Momentary loudness"), Report.LoudnessCurve[Index].MomentaryLufs, SineLufs, LufsTolerance);
				}
			});
		});

		LatentIt(TEXT("gives one curve point for an interval longer than the sound"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Wave = ImportMonoSine(2.f);
			FAudioAnalysisSettings Settings;
			Settings.bAnalyzeLoudnessCurve = true;
			// Far past what an int32 count of 0.1 s blocks can hold.
			Settings.LoudnessCurveIntervalSeconds = 1e12f;
			AnalyzeOne(Wave, Settings, Done, [this](const FAudioAnalysisReport& Report)
			{
				TestEqual(TEXT("Curve points"), Report.LoudnessCurve.Num(), 1);
			});
		});

		LatentIt(TEXT("measures the loudest 3 s window of a sound just over 3 s"), [this](const FDoneDelegate& Done)
		{
			// 3 s of steady sine then 0.3 s of silence: the loudest 3 s window is the sine, about 0.4 dB over the whole sound.
			USoundWave* Wave = ImportWave(1, 3.3f, [](int32 Frame, int32 Channel)
			{
				return Frame < 3 * SampleRate ? Sine(Frame, 1000.f, SineAmplitude) : 0.f;
			});
			AnalyzeOne(Wave, FAudioAnalysisSettings(), Done, [this](const FAudioAnalysisReport& Report)
			{
				TestEqual(TEXT("Max short-term loudness"), Report.MaxShortTermLoudnessLufs, Report.MaxMomentaryLoudnessLufs, 0.1f);
				TestTrue(FString::Printf(TEXT("Max short-term (%.2f) is over the ungated loudness (%.2f)"), Report.MaxShortTermLoudnessLufs, Report.UngatedLoudnessLufs),
					Report.MaxShortTermLoudnessLufs > Report.UngatedLoudnessLufs + 0.3f);
			});
		});

		LatentIt(TEXT("measures the loudness range of a 10 dB step"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Wave = ImportWave(1, 8.f, [](int32 Frame, int32 Channel)
			{
				const float Amplitude = Frame < 4 * SampleRate ? SineAmplitude : SineAmplitude / FMath::Sqrt(10.f);
				return Sine(Frame, 1000.f, Amplitude);
			});
			FAudioAnalysisSettings Settings;
			Settings.bAnalyzeLoudnessRange = true;
			AnalyzeOne(Wave, Settings, Done, [this](const FAudioAnalysisReport& Report)
			{
				TestTrue(FString::Printf(TEXT("Loudness range %.2f LU is about 10"), Report.LoudnessRangeLu), Report.LoudnessRangeLu > 9.f && Report.LoudnessRangeLu < 10.5f);
				TestEqual(TEXT("Max short-term loudness"), Report.MaxShortTermLoudnessLufs, SineLufs, LufsTolerance);
			});
		});

		LatentIt(TEXT("finds onsets"), [this](const FDoneDelegate& Done)
		{
			// 50 ms noise bursts at 0.5 s and 1.5 s.
			TSharedRef<FRandomStream> Random = MakeShared<FRandomStream>(1234);
			USoundWave* Wave = ImportWave(1, 2.f, [Random](int32 Frame, int32 Channel)
			{
				const float Seconds = static_cast<float>(Frame) / SampleRate;
				const bool bInBurst = FMath::Abs(Seconds - 0.525f) < 0.025f || FMath::Abs(Seconds - 1.525f) < 0.025f;
				return bInBurst ? Random->FRandRange(-0.5f, 0.5f) : 0.f;
			});
			FAudioAnalysisSettings Settings;
			Settings.bAnalyzeOnsets = true;
			AnalyzeOne(Wave, Settings, Done, [this](const FAudioAnalysisReport& Report)
			{
				TestEqual(TEXT("A strength per onset"), Report.OnsetStrengths.Num(), Report.OnsetTimesSeconds.Num());
				for (const float Expected : { 0.5f, 1.5f })
				{
					const bool bFound = Report.OnsetTimesSeconds.ContainsByPredicate([Expected](float Time)
					{
						return FMath::Abs(Time - Expected) < 0.05f;
					});
					TestTrue(FString::Printf(TEXT("Onset near %.1f s in [%s]"), Expected, *FString::JoinBy(Report.OnsetTimesSeconds, TEXT(", "), [](float Time) { return FString::SanitizeFloat(Time); })), bFound);
				}
			});
		});

		LatentIt(TEXT("returns reports in input order"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Quiet = ImportMonoSine(1.f, SineAmplitude / 10.f);
			USoundWave* Loud = ImportMonoSine(1.f);
			if (!Quiet || !Loud)
			{
				Done.Execute();
				return;
			}
			Analyze({ Loud, Quiet, Loud }, FAudioAnalysisSettings(), Done, [this, Quiet, Loud](const TArray<FAudioAnalysisReport>& Reports)
			{
				TestEqual(TEXT("First"), Reports[0].Sound.Get(), static_cast<USoundBase*>(Loud));
				TestEqual(TEXT("Second"), Reports[1].Sound.Get(), static_cast<USoundBase*>(Quiet));
				TestEqual(TEXT("Third"), Reports[2].Sound.Get(), static_cast<USoundBase*>(Loud));
				TestEqual(TEXT("Second is 20 dB quieter"), Reports[1].SamplePeakDb, Reports[0].SamplePeakDb - 20.f, 0.05f);
			});
		});

		LatentIt(TEXT("completes an empty batch with no reports"), [this](const FDoneDelegate& Done)
		{
			Analyze({}, FAudioAnalysisSettings(), Done, [](const TArray<FAudioAnalysisReport>& Reports)
			{
			});
		});

		LatentIt(TEXT("fails the result naming a wave whose imported audio cannot be read"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Good = ImportMonoSine(0.5f);
			// Claims more channels than its payload holds, so reading it back fails after the up-front checks pass.
			USoundWave* Broken = ImportMonoSine(0.5f);
			if (!Good || !Broken)
			{
				Done.Execute();
				return;
			}
			Broken->NumChannels = 3;
			Broken->ChannelOffsets.SetNumZeroed(SPEAKER_Count);
			Broken->ChannelSizes.SetNumZeroed(SPEAKER_Count);

			AddExpectedMessagePlain(TEXT("Failed to read wave data"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			WhenComplete(Start({ Good, Broken }, FAudioAnalysisSettings()), Done, [this, Broken](UAudioAnalysisReportsResult& Result)
			{
				const FString Expected = FString::Printf(TEXT("AnalyzeSoundWaves: couldn't read the imported audio of '%s' (%s)"),
					*UE::Audio::EditorScripting::ToDisplayPath(Broken), ParseFailure);
				TestEqual(TEXT("Result error"), Result.Error, Expected);
				TestTrue(TEXT("No reports"), Result.Value.IsEmpty());
			});
		});

		LatentIt(TEXT("lets a completion listener start another analysis"), [this](const FDoneDelegate& Done)
		{
			// OnCompleted listeners run inside the subsystem's tick, so this starts a job while it ticks the others.
			USoundWave* Wave = ImportMonoSine(0.5f);
			UAudioAnalysisReportsResult* First = Wave ? Start({ Wave }, FAudioAnalysisSettings()) : nullptr;
			if (!First)
			{
				Done.Execute();
				return;
			}

			TSharedRef<TStrongObjectPtr<UAudioAnalysisReportsResult>> Second = MakeShared<TStrongObjectPtr<UAudioAnalysisReportsResult>>();
			UAudioAnalysisSubsystemTestListener* Listener = NewTransient<UAudioAnalysisSubsystemTestListener>();
			Listener->OnCompletedFunction = [this, Wave, Second](UAsyncFunctionResult*)
			{
				Second->Reset(Start({ Wave }, FAudioAnalysisSettings()));
			};
			First->OnCompleted.AddDynamic(Listener, &UAudioAnalysisSubsystemTestListener::HandleCompleted);

			const double Deadline = FPlatformTime::Seconds() + 10.0;
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[this, StrongFirst = TStrongObjectPtr<UAudioAnalysisReportsResult>(First), StrongListener = TStrongObjectPtr<UAudioAnalysisSubsystemTestListener>(Listener), Second, Done, Deadline](float)
				{
					const bool bSecondIsComplete = Second->IsValid() && (*Second)->bIsComplete;
					if (!bSecondIsComplete && FPlatformTime::Seconds() < Deadline)
					{
						return true;
					}

					TestTrue(TEXT("First completed"), StrongFirst->bIsComplete);
					TestEqual(TEXT("First error"), StrongFirst->Error, FString());
					if (TestTrue(TEXT("Second analysis completed"), bSecondIsComplete))
					{
						TestEqual(TEXT("Second error"), (*Second)->Error, FString());
						TestEqual(TEXT("Second reports"), (*Second)->Value.Num(), 1);
					}
					Done.Execute();
					return false;
				}));
		});

		It(TEXT("refuses new analysis while the editor shuts down"), [this]()
		{
			// A separate instance, so shutting it down leaves the editor's subsystem alone.
			UAudioAnalysisSubsystem* ShuttingDown = NewTransient<UAudioAnalysisSubsystem>();
			USoundWave* Wave = ImportMonoSine(0.5f);
			if (!Wave)
			{
				return;
			}

			// Restarts on every completion, the way a retry-on-failure handler would. Capped so the old unbounded drain
			// fails this test instead of hanging it.
			constexpr int32 MaxRestarts = 100;
			int32 NumRestarts = 0;
			FString RestartError;
			UAudioAnalysisSubsystemTestListener* Listener = NewTransient<UAudioAnalysisSubsystemTestListener>();
			Listener->OnCompletedFunction = [this, ShuttingDown, Wave, Listener, &NumRestarts, &RestartError](UAsyncFunctionResult*)
			{
				if (NumRestarts++ >= MaxRestarts)
				{
					return;
				}
				UAudioAnalysisReportsResult* Restarted = nullptr;
				RestartError = CaptureErrors([ShuttingDown, Wave, &Restarted]()
				{
					Restarted = ShuttingDown->AnalyzeSoundWaves({ Wave }, FAudioAnalysisSettings());
				});
				if (Restarted)
				{
					Restarted->OnCompleted.AddDynamic(Listener, &UAudioAnalysisSubsystemTestListener::HandleCompleted);
				}
			};

			UAudioAnalysisReportsResult* First = nullptr;
			CaptureErrors([ShuttingDown, Wave, &First]()
			{
				First = ShuttingDown->AnalyzeSoundWaves({ Wave }, FAudioAnalysisSettings());
			});
			if (!TestNotNull(TEXT("First result"), First))
			{
				return;
			}
			First->OnCompleted.AddDynamic(Listener, &UAudioAnalysisSubsystemTestListener::HandleCompleted);

			AddExpectedMessagePlain(TEXT("AnalyzeSoundWaves: the editor is shutting down"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			ShuttingDown->Deinitialize();

			TestEqual(TEXT("First error"), First->Error, FString(TEXT("AnalyzeSoundWaves: the editor shut down before analysis finished")));
			TestEqual(TEXT("Restarts attempted"), NumRestarts, 1);
			TestTrue(FString::Printf(TEXT("'%s' says the editor is shutting down"), *RestartError), RestartError.Contains(TEXT("AnalyzeSoundWaves: the editor is shutting down")));
		});

		LatentIt(TEXT("completes a canceled call with an error"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Wave = ImportMonoSine(1.f);
			UAudioAnalysisReportsResult* Result = Wave ? Start({ Wave }, FAudioAnalysisSettings()) : nullptr;
			if (Result)
			{
				// As the MCP dispatcher does; canceled before the subsystem's first tick picks the call up.
				UE::AsyncFunctionResult::FCancellationSource Source = MakeShared<UE::Tasks::FCancellationToken>();
				Result->SetToolCallContext(UE::AsyncFunctionResult::FAsyncFunctionResultContext{ .CancellationToken = Source });
				Source->Cancel();
			}
			WhenComplete(Result, Done, [this](UAudioAnalysisReportsResult& CanceledResult)
			{
				TestEqual(TEXT("Result error"), CanceledResult.Error, FString(TEXT("AnalyzeSoundWaves: canceled")));
				TestTrue(TEXT("No reports"), CanceledResult.Value.IsEmpty());
			});
		});

		It(TEXT("raises for None, naming its index"), [this]()
		{
			ExpectRaise({ ImportMonoSine(0.5f), nullptr }, FAudioAnalysisSettings(), { TEXT("AnalyzeSoundWaves: Waves[1] must not be None") });
		});

		It(TEXT("raises for a procedural wave"), [this]()
		{
			USoundWaveProcedural* Procedural = NewTransient<USoundWaveProcedural>();
			ExpectRaise({ Procedural }, FAudioAnalysisSettings(), { FString::Printf(TEXT("AnalyzeSoundWaves: '%s' is procedural, so it has no imported audio"), *UE::Audio::EditorScripting::ToDisplayPath(Procedural)) });
		});

		It(TEXT("raises for a wave with no imported audio"), [this]()
		{
			USoundWave* Empty = NewTransient<USoundWave>();
			ExpectRaise({ Empty }, FAudioAnalysisSettings(), { FString::Printf(TEXT("AnalyzeSoundWaves: '%s' has no imported audio"), *UE::Audio::EditorScripting::ToDisplayPath(Empty)) });
		});

		It(TEXT("raises for a wave in a folder the user cannot see"), [this]()
		{
			const FString HiddenFolder = TestFolder / TEXT("Hidden");
			USoundWave* Hidden = ImportWave(1, 0.5f, [](int32 Frame, int32 Channel)
			{
				return Sine(Frame, 1000.f, SineAmplitude);
			}, 0, HiddenFolder);
			if (!Hidden)
			{
				return;
			}

			const FName Owner(TEXT("AudioAnalysisSubsystemSpec"));
			const TSharedRef<FPathPermissionList>& Folders = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().GetFolderPermissionList();
			Folders->AddDenyListItem(Owner, HiddenFolder);
			ON_SCOPE_EXIT
			{
				Folders->UnregisterOwner(Owner);
			};

			ExpectRaise({ Hidden }, FAudioAnalysisSettings(), { FString::Printf(TEXT("AnalyzeSoundWaves: '%s' is not accessible"), *UE::Audio::EditorScripting::ToDisplayPath(Hidden)) });
		});

		It(TEXT("raises for an infinite loudness curve interval"), [this]()
		{
			FAudioAnalysisSettings Settings;
			Settings.bAnalyzeLoudnessCurve = true;
			Settings.LoudnessCurveIntervalSeconds = std::numeric_limits<float>::infinity();
			ExpectRaise({ ImportMonoSine(0.5f) }, Settings, { TEXT("AnalyzeSoundWaves: LoudnessCurveIntervalSeconds must be finite and at least 0.1, not inf") });
		});

		for (const TPair<const TCHAR*, float>& Threshold : TArray<TPair<const TCHAR*, float>>{
			{ TEXT("NaN"), std::numeric_limits<float>::quiet_NaN() },
			{ TEXT("infinity"), std::numeric_limits<float>::infinity() },
			{ TEXT("minus infinity"), -std::numeric_limits<float>::infinity() },
			{ TEXT("a level over full scale"), 1.f } })
		{
			It(FString::Printf(TEXT("raises for a silence threshold of %s"), Threshold.Key), [this, Value = Threshold.Value]()
			{
				FAudioAnalysisSettings Settings;
				Settings.SilenceThresholdDb = Value;
				ExpectRaise({ ImportMonoSine(0.5f) }, Settings, { TEXT("AnalyzeSoundWaves: SilenceThresholdDb must be a finite dBFS level of at most 0, not ") });
			});
		}

		It(TEXT("raises once, naming every bad entry, before doing any work"), [this]()
		{
			USoundWaveProcedural* Procedural = NewTransient<USoundWaveProcedural>();
			FAudioAnalysisSettings Settings;
			Settings.bAnalyzeLoudnessCurve = true;
			Settings.LoudnessCurveIntervalSeconds = 0.05f;
			ExpectRaise({ nullptr, ImportMonoSine(0.5f), Procedural }, Settings, {
				TEXT("AnalyzeSoundWaves: LoudnessCurveIntervalSeconds must be finite and at least 0.1, not 0.05"),
				TEXT("; Waves[0] must not be None; "),
				FString::Printf(TEXT("'%s' is procedural"), *UE::Audio::EditorScripting::ToDisplayPath(Procedural))
			});
		});
	});

	Describe(TEXT("AnalyzeSoundWaveDifference"), [this]()
	{
		LatentIt(TEXT("reports two imports of the same audio as bit-identical"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Reference = ImportMonoSine(1.f);
			USoundWave* Other = ImportMonoSine(1.f);
			Compare(Reference, Other, FAudioDifferenceSettings(), Done, [this, Reference, Other](const FAudioDifferenceReport& Report)
			{
				TestEqual(TEXT("Reference"), Report.Reference.Get(), Reference);
				TestEqual(TEXT("Other"), Report.Other.Get(), Other);
				TestEqual(TEXT("Sample rate"), Report.SampleRate, SampleRate);
				TestEqual(TEXT("Channels"), Report.NumChannels, 1);
				TestTrue(TEXT("Bit-identical"), Report.bBitIdentical);
				TestEqual(TEXT("Alignment offset"), Report.AlignmentOffsetFrames, 0);
				TestEqual(TEXT("Length difference"), Report.LengthDifferenceFrames, 0);
				TestEqual(TEXT("Frames compared"), Report.NumFramesCompared, SampleRate);
				ExpectNoDifference(Report);
				if (TestEqual(TEXT("Channel reports"), Report.Channels.Num(), 1))
				{
					TestEqual(TEXT("Channel name"), Report.Channels[0].ChannelName, FName(TEXT("Mono")));
					ExpectFloor(TEXT("Channel residual RMS"), Report.Channels[0].ResidualRmsDb);
				}
			});
		});

		LatentIt(TEXT("measures a 1 dB level change against the reference"), [this](const FDoneDelegate& Done)
		{
			const float Gain = Audio::ConvertToLinear(-1.f);
			USoundWave* Reference = ImportMonoSine(1.f);
			USoundWave* Other = ImportMonoSine(1.f, SineAmplitude * Gain);
			Compare(Reference, Other, FAudioDifferenceSettings(), Done, [this, Gain](const FAudioDifferenceReport& Report)
			{
				TestFalse(TEXT("Bit-identical"), Report.bBitIdentical);
				TestEqual(TEXT("Max difference"), Report.MaxDifferenceDb, Audio::ConvertToDecibels(SineAmplitude * (1.f - Gain)), 0.05f);
				TestEqual(TEXT("Residual RMS"), Report.ResidualRmsDb, Audio::ConvertToDecibels(SineAmplitude * (1.f - Gain) / UE_SQRT_2), 0.05f);
				TestEqual(TEXT("Residual relative to the reference"), Report.ResidualRelativeDb, Audio::ConvertToDecibels(1.f - Gain), 0.05f);
				if (TestEqual(TEXT("Difference regions"), Report.DifferenceRegions.Num(), 1))
				{
					ExpectRegion(Report.DifferenceRegions[0], 0.f, 1.f);
					TestEqual(TEXT("Region max difference"), Report.DifferenceRegions[0].MaxDifferenceDb, Report.MaxDifferenceDb, 0.f);
				}
			});
		});

		LatentIt(TEXT("finds a 90 degree phase shift that loudness and spectrum analysis cannot see"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Reference = ImportMonoSine(1.f);
			USoundWave* Other = ImportWave(1, 1.f, [](int32 Frame, int32 Channel)
			{
				return Sine(Frame, 1000.0, SineAmplitude, UE_DOUBLE_HALF_PI);
			});
			Compare(Reference, Other, FAudioDifferenceSettings(), Done, [this](const FAudioDifferenceReport& Report)
			{
				// Sine minus cosine has sqrt(2) times the amplitude, so twice the reference's energy.
				TestFalse(TEXT("Bit-identical"), Report.bBitIdentical);
				TestEqual(TEXT("Max difference"), Report.MaxDifferenceDb, Audio::ConvertToDecibels(SineAmplitude * UE_SQRT_2), 0.05f);
				TestEqual(TEXT("Residual relative to the reference"), Report.ResidualRelativeDb, 3.01f, 0.05f);
			});
		});

		LatentIt(TEXT("locates a 20 ms dropout"), [this](const FDoneDelegate& Done)
		{
			constexpr int32 DropoutStart = SampleRate;
			constexpr int32 DropoutFrames = SampleRate / 50;
			USoundWave* Reference = ImportMonoSine(2.f);
			USoundWave* Other = ImportWave(1, 2.f, [](int32 Frame, int32 Channel)
			{
				return Frame >= DropoutStart && Frame < DropoutStart + DropoutFrames ? 0.f : Sine(Frame, 1000.0, SineAmplitude);
			});
			Compare(Reference, Other, FAudioDifferenceSettings(), Done, [this](const FAudioDifferenceReport& Report)
			{
				TestFalse(TEXT("Bit-identical"), Report.bBitIdentical);
				TestEqual(TEXT("Max difference"), Report.MaxDifferenceDb, -20.f, 0.01f);
				if (TestEqual(TEXT("Difference regions"), Report.DifferenceRegions.Num(), 1))
				{
					ExpectRegion(Report.DifferenceRegions[0], 1.f, 1.02f);
				}
				if (TestEqual(TEXT("Channel reports"), Report.Channels.Num(), 1) && TestEqual(TEXT("Channel difference regions"), Report.Channels[0].DifferenceRegions.Num(), 1))
				{
					ExpectRegion(Report.Channels[0].DifferenceRegions[0], 1.f, 1.02f);
				}
			});
		});

		LatentIt(TEXT("aligns a delayed copy, putting what comes before the reference at negative times"), [this](const FDoneDelegate& Done)
		{
			constexpr int32 NumFrames = SampleRate / 2;
			constexpr int32 Delay = 100;
			const TArray<float> Noise = MakeNoise(NumFrames, 1);
			// A quiet lead-in the reference doesn't have.
			TArray<float> Delayed = MakeNoise(Delay, 2, 0.01f);
			Delayed.Append(Noise);
			USoundWave* Reference = ImportSamples(Noise);
			USoundWave* Other = ImportSamples(MoveTemp(Delayed));

			FAudioDifferenceSettings Settings;
			Settings.bAlign = true;
			Compare(Reference, Other, Settings, Done, [this](const FAudioDifferenceReport& Report)
			{
				TestEqual(TEXT("Alignment offset"), Report.AlignmentOffsetFrames, Delay);
				TestEqual(TEXT("Length difference"), Report.LengthDifferenceFrames, Delay);
				TestEqual(TEXT("Frames compared"), Report.NumFramesCompared, NumFrames + Delay);
				TestFalse(TEXT("Bit-identical"), Report.bBitIdentical);
				if (TestEqual(TEXT("Difference regions"), Report.DifferenceRegions.Num(), 1))
				{
					ExpectRegion(Report.DifferenceRegions[0], -Delay * FrameSeconds, 0.f);
				}
			});
		});

		LatentIt(TEXT("aligns a copy that starts early, comparing the reference's uncovered start with silence"), [this](const FDoneDelegate& Done)
		{
			constexpr int32 NumFrames = SampleRate / 2;
			constexpr int32 Advance = 200;
			const TArray<float> Noise = MakeNoise(NumFrames, 3);
			USoundWave* Reference = ImportSamples(Noise);
			USoundWave* Other = ImportSamples(TArray<float>(Noise.GetData() + Advance, NumFrames - Advance));

			FAudioDifferenceSettings Settings;
			Settings.bAlign = true;
			Compare(Reference, Other, Settings, Done, [this](const FAudioDifferenceReport& Report)
			{
				TestEqual(TEXT("Alignment offset"), Report.AlignmentOffsetFrames, -Advance);
				TestEqual(TEXT("Length difference"), Report.LengthDifferenceFrames, -Advance);
				TestEqual(TEXT("Frames compared"), Report.NumFramesCompared, NumFrames);
				if (TestEqual(TEXT("Difference regions"), Report.DifferenceRegions.Num(), 1))
				{
					ExpectRegion(Report.DifferenceRegions[0], 0.f, Advance * FrameSeconds);
				}
			});
		});

		// At 48 kHz, lags past about 0.455 s need a larger correlator FFT than the vector FFT factory supports.
		LatentIt(TEXT("aligns a delay longer than one correlator block covers"), [this](const FDoneDelegate& Done)
		{
			constexpr int32 NumFrames = SampleRate * 3 / 2;
			constexpr int32 Delay = SampleRate * 7 / 10;
			const TArray<float> Noise = MakeNoise(NumFrames, 5);
			TArray<float> Delayed = MakeNoise(Delay, 6, 0.01f);
			Delayed.Append(Noise);
			USoundWave* Reference = ImportSamples(Noise);
			USoundWave* Other = ImportSamples(MoveTemp(Delayed));

			FAudioDifferenceSettings Settings;
			Settings.bAlign = true;
			Settings.MaxAlignmentSeconds = 1.f;
			Compare(Reference, Other, Settings, Done, [this](const FAudioDifferenceReport& Report)
			{
				TestEqual(TEXT("Alignment offset"), Report.AlignmentOffsetFrames, Delay);
			});
		});

		LatentIt(TEXT("aligns an advance longer than one correlator block covers"), [this](const FDoneDelegate& Done)
		{
			constexpr int32 NumFrames = SampleRate * 3 / 2;
			constexpr int32 Advance = SampleRate * 7 / 10;
			const TArray<float> Noise = MakeNoise(NumFrames, 7);
			USoundWave* Reference = ImportSamples(Noise);
			USoundWave* Other = ImportSamples(TArray<float>(Noise.GetData() + Advance, NumFrames - Advance));

			FAudioDifferenceSettings Settings;
			Settings.bAlign = true;
			Settings.MaxAlignmentSeconds = 1.f;
			Compare(Reference, Other, Settings, Done, [this](const FAudioDifferenceReport& Report)
			{
				TestEqual(TEXT("Alignment offset"), Report.AlignmentOffsetFrames, -Advance);
			});
		});

		LatentIt(TEXT("keeps no offset when nothing correlates within the window"), [this](const FDoneDelegate& Done)
		{
			// The same burst, further apart than MaxAlignmentSeconds reaches, so every lag tried correlates exactly 0. The
			// correlator's block still holds both, and its FFT leaves roundoff at those lags.
			constexpr int32 NumFrames = SampleRate / 2;
			constexpr int32 BurstFrames = 1000;
			constexpr int32 Gap = 8000;
			const TArray<float> Burst = MakeNoise(BurstFrames, 8);
			TArray<float> First = Burst;
			First.SetNumZeroed(NumFrames);
			TArray<float> Later;
			Later.SetNumZeroed(Gap);
			Later.Append(Burst);
			Later.SetNumZeroed(NumFrames);
			USoundWave* Reference = ImportSamples(MoveTemp(First));
			USoundWave* Other = ImportSamples(MoveTemp(Later));

			FAudioDifferenceSettings Settings;
			Settings.bAlign = true;
			Compare(Reference, Other, Settings, Done, [this](const FAudioDifferenceReport& Report)
			{
				TestEqual(TEXT("Alignment offset"), Report.AlignmentOffsetFrames, 0);
			});
		});

		LatentIt(TEXT("keeps silence at no offset when aligning"), [this](const FDoneDelegate& Done)
		{
			const FSampleFunction Silence = [](int32 Frame, int32 Channel)
			{
				return 0.f;
			};
			USoundWave* Reference = ImportWave(1, 0.5f, Silence);
			USoundWave* Other = ImportWave(1, 0.5f, Silence);

			FAudioDifferenceSettings Settings;
			Settings.bAlign = true;
			Compare(Reference, Other, Settings, Done, [this](const FAudioDifferenceReport& Report)
			{
				TestEqual(TEXT("Alignment offset"), Report.AlignmentOffsetFrames, 0);
				TestTrue(TEXT("Bit-identical"), Report.bBitIdentical);
				ExpectNoDifference(Report);
			});
		});

		LatentIt(TEXT("ignores MaxAlignmentSeconds when not aligning"), [this](const FDoneDelegate& Done)
		{
			FAudioDifferenceSettings Settings;
			Settings.MaxAlignmentSeconds = std::numeric_limits<float>::quiet_NaN();
			Compare(ImportMonoSine(0.5f), ImportMonoSine(0.5f), Settings, Done, [this](const FAudioDifferenceReport& Report)
			{
				TestTrue(TEXT("Bit-identical"), Report.bBitIdentical);
			});
		});

		LatentIt(TEXT("counts a longer tail as a difference"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Reference = ImportMonoSine(1.f);
			USoundWave* Other = ImportMonoSine(1.1f);
			Compare(Reference, Other, FAudioDifferenceSettings(), Done, [this](const FAudioDifferenceReport& Report)
			{
				TestFalse(TEXT("Bit-identical"), Report.bBitIdentical);
				TestEqual(TEXT("Length difference"), Report.LengthDifferenceFrames, SampleRate / 10);
				TestEqual(TEXT("Frames compared"), Report.NumFramesCompared, SampleRate + SampleRate / 10);
				// A tenth of the reference's energy.
				TestEqual(TEXT("Residual relative to the reference"), Report.ResidualRelativeDb, -10.f, 0.05f);
				if (TestEqual(TEXT("Difference regions"), Report.DifferenceRegions.Num(), 1))
				{
					ExpectRegion(Report.DifferenceRegions[0], 1.f, 1.1f);
				}
			});
		});

		LatentIt(TEXT("leaves a difference of one 16-bit step out of the regions"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Reference = ImportMonoSine(0.5f);
			USoundWave* Other = ImportWave(1, 0.5f, [](int32 Frame, int32 Channel)
			{
				return Sine(Frame, 1000.0, SineAmplitude) + 1.f / 32768.f;
			});
			Compare(Reference, Other, FAudioDifferenceSettings(), Done, [this](const FAudioDifferenceReport& Report)
			{
				TestFalse(TEXT("Bit-identical"), Report.bBitIdentical);
				TestEqual(TEXT("Max difference"), Report.MaxDifferenceDb, -90.31f, 0.01f);
				TestTrue(TEXT("No difference regions"), Report.DifferenceRegions.IsEmpty());
			});
		});

		LatentIt(TEXT("reports a difference that reaches a lower threshold"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Reference = ImportMonoSine(0.5f);
			USoundWave* Other = ImportWave(1, 0.5f, [](int32 Frame, int32 Channel)
			{
				return Sine(Frame, 1000.0, SineAmplitude) + 1.f / 32768.f;
			});
			FAudioDifferenceSettings Settings;
			Settings.ThresholdDb = -100.f;
			Compare(Reference, Other, Settings, Done, [this](const FAudioDifferenceReport& Report)
			{
				if (TestEqual(TEXT("Difference regions"), Report.DifferenceRegions.Num(), 1))
				{
					ExpectRegion(Report.DifferenceRegions[0], 0.f, 0.5f);
				}
			});
		});

		LatentIt(TEXT("measures each channel on its own"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Reference = ImportWave(2, 0.5f, [](int32 Frame, int32 Channel)
			{
				return Sine(Frame, 1000.0, SineAmplitude);
			});
			USoundWave* Other = ImportWave(2, 0.5f, [](int32 Frame, int32 Channel)
			{
				return Channel == 0 ? Sine(Frame, 1000.0, SineAmplitude) : 0.f;
			});
			Compare(Reference, Other, FAudioDifferenceSettings(), Done, [this](const FAudioDifferenceReport& Report)
			{
				TestEqual(TEXT("Max difference"), Report.MaxDifferenceDb, -20.f, 0.01f);
				// The whole difference is in one of two channels.
				TestEqual(TEXT("Residual RMS"), Report.ResidualRmsDb, -23.01f - 3.01f, 0.05f);
				TestEqual(TEXT("Residual relative to the reference"), Report.ResidualRelativeDb, -3.01f, 0.05f);
				if (!TestEqual(TEXT("Channel reports"), Report.Channels.Num(), 2))
				{
					return;
				}
				const FAudioChannelDifference& Left = Report.Channels[0];
				const FAudioChannelDifference& Right = Report.Channels[1];
				TestEqual(TEXT("Left name"), Left.ChannelName, FName(TEXT("FrontLeft")));
				TestEqual(TEXT("Right name"), Right.ChannelName, FName(TEXT("FrontRight")));
				ExpectFloor(TEXT("Left max difference"), Left.MaxDifferenceDb);
				ExpectFloor(TEXT("Left residual RMS"), Left.ResidualRmsDb);
				TestTrue(TEXT("Left has no difference regions"), Left.DifferenceRegions.IsEmpty());
				TestEqual(TEXT("Right max difference"), Right.MaxDifferenceDb, -20.f, 0.01f);
				TestEqual(TEXT("Right residual RMS"), Right.ResidualRmsDb, -23.01f, 0.05f);
				if (TestEqual(TEXT("Right difference regions"), Right.DifferenceRegions.Num(), 1))
				{
					ExpectRegion(Right.DifferenceRegions[0], 0.f, 0.5f);
				}
			});
		});

		LatentIt(TEXT("compares the audio after its transformations"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Reference = ImportMonoSine(0.5f);
			USoundWave* Other = ImportMonoSine(0.5f);
			if (!Reference || !Other)
			{
				Done.Execute();
				return;
			}
			UAudioAnalysisSubsystemTestGain* Gain = NewObject<UAudioAnalysisSubsystemTestGain>(Other);
			Gain->GainDb = Audio::ConvertToDecibels(2.f);
			Other->Transformations.Add(Gain);

			Compare(Reference, Other, FAudioDifferenceSettings(), Done, [this](const FAudioDifferenceReport& Report)
			{
				// Twice the reference, so the difference is the reference itself.
				TestEqual(TEXT("Max difference"), Report.MaxDifferenceDb, -20.f, 0.01f);
				TestEqual(TEXT("Residual relative to the reference"), Report.ResidualRelativeDb, 0.f, 0.01f);
			});
		});

		LatentIt(TEXT("fails the result naming a wave whose transformations change its channel count"), [this](const FDoneDelegate& Done)
		{
			const FSampleFunction Tone = [](int32 Frame, int32 Channel)
			{
				return Sine(Frame, 1000.0, SineAmplitude);
			};
			USoundWave* Reference = ImportWave(2, 0.5f, Tone);
			USoundWave* Changed = ImportWave(2, 0.5f, Tone);
			if (!Reference || !Changed)
			{
				Done.Execute();
				return;
			}
			Changed->Transformations.Add(NewObject<UAudioAnalysisSubsystemTestKeepFirstChannel>(Changed));
			ExpectDifferenceFailure(Reference, Changed, Done, FString::Printf(
				TEXT("AnalyzeSoundWaveDifference: the transformations of '%s' change the sample rate or channel count, which the cook doesn't support"),
				*UE::Audio::EditorScripting::ToDisplayPath(Changed)));
		});

		LatentIt(TEXT("fails the result for sounds with different speaker layouts"), [this](const FDoneDelegate& Done)
		{
			const FSampleFunction Tone = [](int32 Frame, int32 Channel)
			{
				return Sine(Frame, 1000.0, SineAmplitude);
			};
			USoundWave* Quad = ImportWave(4, 0.5f, Tone, MaskQuad);
			USoundWave* Moved = ImportWave(4, 0.5f, Tone, MaskQuad);
			if (!Quad || !Moved)
			{
				Done.Execute();
				return;
			}
			// The importer picks speakers by channel count alone, so moving a channel to another speaker stands in for a
			// wave made some other way.
			Moved->ChannelOffsets[SPEAKER_LeftBack] = Moved->ChannelOffsets[SPEAKER_LeftSurround];
			Moved->ChannelSizes[SPEAKER_LeftBack] = Moved->ChannelSizes[SPEAKER_LeftSurround];
			Moved->ChannelOffsets[SPEAKER_LeftSurround] = 0;
			Moved->ChannelSizes[SPEAKER_LeftSurround] = 0;
			ExpectDifferenceFailure(Quad, Moved, Done, FString::Printf(
				TEXT("AnalyzeSoundWaveDifference: '%s' and '%s' have different speaker layouts"),
				*UE::Audio::EditorScripting::ToDisplayPath(Quad), *UE::Audio::EditorScripting::ToDisplayPath(Moved)));
		});

		LatentIt(TEXT("names an ambisonic sound's channels W, Y, Z and X"), [this](const FDoneDelegate& Done)
		{
			const FSampleFunction Tone = [](int32 Frame, int32 Channel)
			{
				return Sine(Frame, 1000.0, SineAmplitude);
			};
			USoundWave* Reference = ImportAmbiXWave(0.5f, Tone);
			USoundWave* Other = ImportAmbiXWave(0.5f, Tone);
			Compare(Reference, Other, FAudioDifferenceSettings(), Done, [this](const FAudioDifferenceReport& Report)
			{
				TestTrue(TEXT("Bit-identical"), Report.bBitIdentical);
				const TArray<FName> ExpectedNames = { TEXT("W"), TEXT("Y"), TEXT("Z"), TEXT("X") };
				if (TestEqual(TEXT("Channel reports"), Report.Channels.Num(), ExpectedNames.Num()))
				{
					for (int32 Channel = 0; Channel < ExpectedNames.Num(); ++Channel)
					{
						TestEqual(FString::Printf(TEXT("Channel %d name"), Channel), Report.Channels[Channel].ChannelName, ExpectedNames[Channel]);
					}
				}
			});
		});

		LatentIt(TEXT("fails the result for an ambisonic sound and a quad sound"), [this](const FDoneDelegate& Done)
		{
			const FSampleFunction Tone = [](int32 Frame, int32 Channel)
			{
				return Sine(Frame, 1000.0, SineAmplitude);
			};
			// Both keep their channels in the same quad slots.
			USoundWave* Ambisonic = ImportAmbiXWave(0.5f, Tone);
			USoundWave* Quad = ImportWave(4, 0.5f, Tone, MaskQuad);
			ExpectDifferenceFailure(Ambisonic, Quad, Done, FString::Printf(
				TEXT("AnalyzeSoundWaveDifference: '%s' and '%s' have different speaker layouts"),
				*UE::Audio::EditorScripting::ToDisplayPath(Ambisonic), *UE::Audio::EditorScripting::ToDisplayPath(Quad)));
		});

		LatentIt(TEXT("fails the result when the imported audio has different sample rates"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Reference = ImportMonoSine(0.5f);
			USoundWave* Other = ImportWave(1, 0.5f, [](int32 Frame, int32 Channel)
			{
				return Sine(Frame, 1000.0, SineAmplitude);
			}, 0, TestFolder, 44100);
			if (!Reference || !Other)
			{
				Done.Execute();
				return;
			}
			// Passes the check of the waves' settings, so only the imported audio shows the difference.
			Other->SetImportedSampleRate(SampleRate);
			ExpectDifferenceFailure(Reference, Other, Done, FString::Printf(
				TEXT("AnalyzeSoundWaveDifference: the imported audio of '%s' and '%s' has different sample rates (48000 and 44100 Hz)"),
				*UE::Audio::EditorScripting::ToDisplayPath(Reference), *UE::Audio::EditorScripting::ToDisplayPath(Other)));
		});

		LatentIt(TEXT("fails the result naming the waves whose imported audio cannot be read"), [this](const FDoneDelegate& Done)
		{
			// Each claims more channels than its payload holds, so reading it back fails after the up-front checks pass.
			USoundWave* First = ImportMonoSine(0.5f);
			USoundWave* Second = ImportMonoSine(0.5f);
			if (!First || !Second)
			{
				Done.Execute();
				return;
			}
			for (USoundWave* Broken : TArray<USoundWave*>{ First, Second })
			{
				Broken->NumChannels = 3;
				Broken->ChannelOffsets.SetNumZeroed(SPEAKER_Count);
				Broken->ChannelSizes.SetNumZeroed(SPEAKER_Count);
			}
			AddExpectedMessagePlain(TEXT("Failed to read wave data"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
			ExpectDifferenceFailure(First, Second, Done, FString::Printf(
				TEXT("AnalyzeSoundWaveDifference: couldn't read the imported audio of '%s' (%s), '%s' (%s)"),
				*UE::Audio::EditorScripting::ToDisplayPath(First), ParseFailure, *UE::Audio::EditorScripting::ToDisplayPath(Second), ParseFailure));
		});

		LatentIt(TEXT("completes a canceled call with an error"), [this](const FDoneDelegate& Done)
		{
			USoundWave* Wave = ImportMonoSine(1.f);
			UAudioDifferenceResult* Result = Wave ? StartDifference(Wave, Wave, FAudioDifferenceSettings()) : nullptr;
			if (Result)
			{
				// As the MCP dispatcher does; canceled before the subsystem's first tick picks the call up.
				UE::AsyncFunctionResult::FCancellationSource Source = MakeShared<UE::Tasks::FCancellationToken>();
				Result->SetToolCallContext(UE::AsyncFunctionResult::FAsyncFunctionResultContext{ .CancellationToken = Source });
				Source->Cancel();
			}
			WhenComplete(Result, Done, [this](UAudioDifferenceResult& CanceledResult)
			{
				TestEqual(TEXT("Result error"), CanceledResult.Error, FString(TEXT("AnalyzeSoundWaveDifference: canceled")));
			});
		});

		It(TEXT("cancels a comparison when the editor shuts down, and refuses new ones"), [this]()
		{
			// A separate instance, so shutting it down leaves the editor's subsystem alone.
			UAudioAnalysisSubsystem* ShuttingDown = NewTransient<UAudioAnalysisSubsystem>();
			USoundWave* Wave = ImportMonoSine(0.5f);
			if (!Wave)
			{
				return;
			}

			UAudioDifferenceResult* First = nullptr;
			CaptureErrors([ShuttingDown, Wave, &First]()
			{
				First = ShuttingDown->AnalyzeSoundWaveDifference(Wave, Wave, FAudioDifferenceSettings());
			});
			if (!TestNotNull(TEXT("First result"), First))
			{
				return;
			}
			ShuttingDown->Deinitialize();
			TestEqual(TEXT("First error"), First->Error, FString(TEXT("AnalyzeSoundWaveDifference: the editor shut down before analysis finished")));

			AddExpectedMessagePlain(TEXT("AnalyzeSoundWaveDifference: the editor is shutting down"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			UAudioDifferenceResult* Second = nullptr;
			const FString Raised = CaptureErrors([ShuttingDown, Wave, &Second]()
			{
				Second = ShuttingDown->AnalyzeSoundWaveDifference(Wave, Wave, FAudioDifferenceSettings());
			});
			TestNull(TEXT("Second result"), Second);
			TestTrue(FString::Printf(TEXT("'%s' says the editor is shutting down"), *Raised), Raised.Contains(TEXT("AnalyzeSoundWaveDifference: the editor is shutting down")));
		});

		It(TEXT("raises for None, naming which input"), [this]()
		{
			USoundWave* Wave = ImportMonoSine(0.5f);
			ExpectDifferenceRaise(nullptr, Wave, FAudioDifferenceSettings(), { TEXT("AnalyzeSoundWaveDifference: Reference must not be None") });
			ExpectDifferenceRaise(Wave, nullptr, FAudioDifferenceSettings(), { TEXT("AnalyzeSoundWaveDifference: Other must not be None") });
		});

		It(TEXT("raises for a procedural wave"), [this]()
		{
			USoundWaveProcedural* Procedural = NewTransient<USoundWaveProcedural>();
			ExpectDifferenceRaise(ImportMonoSine(0.5f), Procedural, FAudioDifferenceSettings(),
				{ FString::Printf(TEXT("AnalyzeSoundWaveDifference: '%s' is procedural, so it has no imported audio"), *UE::Audio::EditorScripting::ToDisplayPath(Procedural)) });
		});

		It(TEXT("raises for a wave with no imported audio"), [this]()
		{
			USoundWave* Empty = NewTransient<USoundWave>();
			ExpectDifferenceRaise(Empty, ImportMonoSine(0.5f), FAudioDifferenceSettings(),
				{ FString::Printf(TEXT("AnalyzeSoundWaveDifference: '%s' has no imported audio"), *UE::Audio::EditorScripting::ToDisplayPath(Empty)) });
		});

		It(TEXT("raises for a wave in a folder the user cannot see"), [this]()
		{
			const FString HiddenFolder = TestFolder / TEXT("Hidden");
			USoundWave* Hidden = ImportWave(1, 0.5f, [](int32 Frame, int32 Channel)
			{
				return Sine(Frame, 1000.f, SineAmplitude);
			}, 0, HiddenFolder);
			if (!Hidden)
			{
				return;
			}

			const FName Owner(TEXT("AudioAnalysisSubsystemSpec"));
			const TSharedRef<FPathPermissionList>& Folders = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().GetFolderPermissionList();
			Folders->AddDenyListItem(Owner, HiddenFolder);
			ON_SCOPE_EXIT
			{
				Folders->UnregisterOwner(Owner);
			};

			ExpectDifferenceRaise(ImportMonoSine(0.5f), Hidden, FAudioDifferenceSettings(),
				{ FString::Printf(TEXT("AnalyzeSoundWaveDifference: '%s' is not accessible"), *UE::Audio::EditorScripting::ToDisplayPath(Hidden)) });
		});

		It(TEXT("raises for sounds with different channel counts"), [this]()
		{
			USoundWave* Mono = ImportMonoSine(0.5f);
			USoundWave* Stereo = ImportWave(2, 0.5f, [](int32 Frame, int32 Channel)
			{
				return Sine(Frame, 1000.f, SineAmplitude);
			});
			ExpectDifferenceRaise(Mono, Stereo, FAudioDifferenceSettings(), { FString::Printf(
				TEXT("AnalyzeSoundWaveDifference: '%s' and '%s' have different channel counts (1 and 2)"),
				*UE::Audio::EditorScripting::ToDisplayPath(Mono), *UE::Audio::EditorScripting::ToDisplayPath(Stereo)) });
		});

		It(TEXT("raises for sounds with different sample rates"), [this]()
		{
			USoundWave* Reference = ImportMonoSine(0.5f);
			USoundWave* Other = ImportWave(1, 0.5f, [](int32 Frame, int32 Channel)
			{
				return Sine(Frame, 1000.f, SineAmplitude);
			}, 0, TestFolder, 44100);
			ExpectDifferenceRaise(Reference, Other, FAudioDifferenceSettings(), { FString::Printf(
				TEXT("AnalyzeSoundWaveDifference: '%s' and '%s' have different sample rates (48000 and 44100 Hz)"),
				*UE::Audio::EditorScripting::ToDisplayPath(Reference), *UE::Audio::EditorScripting::ToDisplayPath(Other)) });
		});

		for (const TPair<const TCHAR*, float>& Threshold : TArray<TPair<const TCHAR*, float>>{
			{ TEXT("NaN"), std::numeric_limits<float>::quiet_NaN() },
			{ TEXT("infinity"), std::numeric_limits<float>::infinity() },
			{ TEXT("minus infinity"), -std::numeric_limits<float>::infinity() } })
		{
			It(FString::Printf(TEXT("raises for a threshold of %s"), Threshold.Key), [this, Value = Threshold.Value]()
			{
				FAudioDifferenceSettings Settings;
				Settings.ThresholdDb = Value;
				ExpectDifferenceRaise(ImportMonoSine(0.5f), ImportMonoSine(0.5f), Settings, { TEXT("AnalyzeSoundWaveDifference: ThresholdDb must be finite, not ") });
			});
		}

		for (const TPair<const TCHAR*, float>& MaxAlignment : TArray<TPair<const TCHAR*, float>>{
			{ TEXT("0"), 0.f },
			{ TEXT("NaN"), std::numeric_limits<float>::quiet_NaN() },
			{ TEXT("over 1 s"), 1.5f } })
		{
			It(FString::Printf(TEXT("raises for a maximum alignment of %s"), MaxAlignment.Key), [this, Value = MaxAlignment.Value]()
			{
				FAudioDifferenceSettings Settings;
				Settings.bAlign = true;
				Settings.MaxAlignmentSeconds = Value;
				ExpectDifferenceRaise(ImportMonoSine(0.5f), ImportMonoSine(0.5f), Settings, { TEXT("AnalyzeSoundWaveDifference: MaxAlignmentSeconds must be more than 0 and at most 1, not ") });
			});
		}

		It(TEXT("raises once, naming every problem, before doing any work"), [this]()
		{
			USoundWaveProcedural* Procedural = NewTransient<USoundWaveProcedural>();
			FAudioDifferenceSettings Settings;
			Settings.ThresholdDb = std::numeric_limits<float>::infinity();
			ExpectDifferenceRaise(nullptr, Procedural, Settings, {
				TEXT("AnalyzeSoundWaveDifference: ThresholdDb must be finite, not inf"),
				TEXT("; Reference must not be None; "),
				FString::Printf(TEXT("'%s' is procedural"), *UE::Audio::EditorScripting::ToDisplayPath(Procedural))
			});
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
