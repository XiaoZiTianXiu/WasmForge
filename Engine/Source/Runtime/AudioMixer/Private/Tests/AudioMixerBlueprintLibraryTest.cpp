// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AudioDevice.h"
#include "AudioDeviceManager.h"
#include "AudioMixerBlueprintLibrary.h"
#include "AudioMixerDevice.h"
#include "AudioMixerSubmix.h"
#include "AudioThread.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Sound/SoundSubmix.h"
#include "SubmixEffects/AudioMixerSubmixEffectEQ.h"
#include "Templates/Function.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

BEGIN_DEFINE_SPEC(
	FAudioMixerBlueprintLibrarySpec,
	TEXT("Audio.Mixer.AudioMixerBlueprintLibrary"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	const UObject* WorldContext = nullptr;
	Audio::FMixerDevice* MixerDevice = nullptr;
	TStrongObjectPtr<USoundSubmix> Submix;
	TStrongObjectPtr<USubmixEffectSubmixEQPreset> Preset;
	TStrongObjectPtr<USubmixEffectSubmixEQPreset> OtherPreset;
	TStrongObjectPtr<UWorld> ScratchWorld;
	FTSTicker::FDelegateHandle WaitHandle;
	// USoundSubmix also takes an FAudioDevice*, so a bare nullptr is ambiguous.
	static constexpr const UObject* NoWorldContext = nullptr;
	// Unique to this run, so the cleanup never deletes anything it didn't write.
	const FString RunId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString RecordingFolder = TEXT("AudioMixerBlueprintLibrarySpec_") + RunId;
	// A file by this name in the bounce folder keeps the wav writer from creating BlockedFolder under it.
	const FString BlockingFile = TEXT("AudioMixerBlueprintLibrarySpecBlocked_") + RunId;
	const FString BlockedFolder = BlockingFile / TEXT("Takes");

	static FString GetRenderModeName(EAudioDeviceRenderMode RenderMode)
	{
		return StaticEnum<EAudioDeviceRenderMode>()->GetNameStringByValue(static_cast<int64>(RenderMode));
	}

	// A world whose audio device the library resolves, so the calls reach the device as a script's would.
	static const UObject* FindWorldContext()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.World())
			{
				return Context.World();
			}
		}
		return nullptr;
	}

	// RaiseScriptError only reports from inside a script frame, which a direct C++ call doesn't have.
	static FString CaptureErrors(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}

	// The function logs the error for C++ callers and raises it for script, which logs it again.
	void ExpectRaise(const FString& Expected, TFunction<void()>&& Call)
	{
		AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
		const FString Raised = CaptureErrors(MoveTemp(Call));
		TestTrue(FString::Printf(TEXT("Raised the expected script error (got '%s')"), *Raised), Raised.Contains(Expected));
	}

	void ExpectNoRaise(const FString& What, TFunction<void()>&& Call)
	{
		TestEqual(What, CaptureErrors(MoveTemp(Call)), FString());
	}

	// For a raise whose text the caller expects in the log, since how often it's logged differs by entry point. The failure
	// message leaves out the expected text: an expected message would match it and hide the failure.
	void TestRaised(const FString& Expected, TFunction<void()>&& Call)
	{
		const FString Raised = CaptureErrors(MoveTemp(Call));
		TestTrue(FString::Printf(TEXT("Raised the expected error, not [%s]"), *Raised), Raised.Contains(Expected));
	}

	// Under the bounce folder, where the recording tests write.
	static FString GetBouncedPath(const FString& RelativePath)
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("BouncedWavFiles") / RelativePath);
	}

	// A realtime device renders on its own thread, a non-realtime one each tick, so wait on both before stopping a recording.
	void AfterRendering(TFunction<void()>&& Then)
	{
		const double ReadySeconds = FPlatformTime::Seconds() + 0.25;
		TSharedRef<int32> NumTicks = MakeShared<int32>(0);
		WhenTrue([ReadySeconds, NumTicks]()
			{
				return ++(*NumTicks) >= 5 && FPlatformTime::Seconds() >= ReadySeconds;
			},
			[Then = MoveTemp(Then)](bool)
			{
				Then();
			});
	}

	// Without a separate audio thread the call checks at once and raises; with one, the device logs once the queued call runs.
	void ExpectNotRunning(const TCHAR* FunctionName, const TCHAR* DeviceFunctionName, TFunction<void()>&& Call)
	{
		const FString NotRunning = Submix->GetPathName() + TEXT("' isn't running on this audio device");
		if (IsInAudioThread())
		{
			ExpectRaise(FString::Printf(TEXT("%s: '"), FunctionName) + NotRunning, MoveTemp(Call));
			return;
		}
		AddExpectedMessagePlain(FString::Printf(TEXT("%s: '"), DeviceFunctionName) + NotRunning, ELogVerbosity::Warning,
			EAutomationExpectedMessageFlags::Contains, 1);
		ExpectNoRaise(FString::Printf(TEXT("%s raised"), FunctionName), MoveTemp(Call));
		FlushAudioThread();
	}

	bool IsSubmixRunning() const
	{
		return MixerDevice && MixerDevice->GetSubmixInstance(Submix.Get()).IsValid();
	}

	// Starting and stopping analysis are queued for the audio thread when it runs.
	static void FlushAudioThread()
	{
		FAudioCommandFence Fence;
		Fence.BeginFence();
		Fence.Wait();
	}

	// Returns how many magnitudes came back, or INDEX_NONE if the call raised.
	int32 ReadMagnitudes(USoundSubmix* AnalyzedSubmix)
	{
		TArray<float> Magnitudes;
		const FString Raised = CaptureErrors([this, AnalyzedSubmix, &Magnitudes]()
		{
			UAudioMixerBlueprintLibrary::GetMagnitudeForFrequencies(WorldContext, { 500.0f, 1000.0f }, Magnitudes, AnalyzedSubmix);
		});
		return Raised.IsEmpty() ? Magnitudes.Num() : INDEX_NONE;
	}

	int32 GetNumEffects() const
	{
		const Audio::FMixerSubmixPtr Instance = MixerDevice ? MixerDevice->GetSubmixInstance(Submix.Get()).Pin() : nullptr;
		return Instance.IsValid() ? Instance->GetNumEffects() : INDEX_NONE;
	}

	// Registration and effect edits run on the audio threads, so wait for their result rather than a number of frames.
	void WhenTrue(TFunction<bool()>&& Condition, TFunction<void(bool)>&& Then)
	{
		const double Deadline = FPlatformTime::Seconds() + 5.0;
		WaitHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[Deadline, Condition = MoveTemp(Condition), Then = MoveTemp(Then)](float)
			{
				const bool bMet = Condition();
				if (!bMet && FPlatformTime::Seconds() < Deadline)
				{
					return true;
				}
				Then(bMet);
				return false;
			}));
	}

END_DEFINE_SPEC(FAudioMixerBlueprintLibrarySpec)

void FAudioMixerBlueprintLibrarySpec::Define()
{
	BeforeEach([this]()
	{
		WorldContext = FindWorldContext();
		TestNotNull(TEXT("World context"), WorldContext);
		MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContext);
		Submix.Reset(NewObject<USoundSubmix>());
		Preset.Reset(NewObject<USubmixEffectSubmixEQPreset>());
		OtherPreset.Reset(NewObject<USubmixEffectSubmixEQPreset>());
	});

	AfterEach([this]()
	{
		FTSTicker::RemoveTicker(WaitHandle);
		if (ScratchWorld.IsValid())
		{
			ScratchWorld->SetAudioDevice(FAudioDeviceHandle());
			ScratchWorld.Reset();
		}
		if (MixerDevice)
		{
			MixerDevice->UnregisterSoundSubmix(Submix.Get(), false /* bReparentChildren */);
		}
		Submix.Reset();
		Preset.Reset();
		OtherPreset.Reset();
		ScratchWorld.Reset();
	});

	Describe(TEXT("Arguments"), [this]()
	{
		It(TEXT("raise for a None submix"), [this]()
		{
			ExpectRaise(TEXT("AddSubmixEffect: SoundSubmix must not be None"), [this]()
			{
				UAudioMixerBlueprintLibrary::AddSubmixEffect(WorldContext, nullptr, Preset.Get());
			});
			ExpectRaise(TEXT("RemoveSubmixEffect: SoundSubmix must not be None"), [this]()
			{
				UAudioMixerBlueprintLibrary::RemoveSubmixEffect(WorldContext, nullptr, Preset.Get());
			});
			ExpectRaise(TEXT("RemoveSubmixEffectAtIndex: SoundSubmix must not be None"), [this]()
			{
				UAudioMixerBlueprintLibrary::RemoveSubmixEffectAtIndex(WorldContext, nullptr, 0);
			});
			ExpectRaise(TEXT("ReplaceSubmixEffect: SoundSubmix must not be None"), [this]()
			{
				UAudioMixerBlueprintLibrary::ReplaceSubmixEffect(WorldContext, nullptr, 0, Preset.Get());
			});
			ExpectRaise(TEXT("ClearSubmixEffects: SoundSubmix must not be None"), [this]()
			{
				UAudioMixerBlueprintLibrary::ClearSubmixEffects(WorldContext, nullptr);
			});
			ExpectRaise(TEXT("SetSubmixEffectChainOverride: SoundSubmix must not be None"), [this]()
			{
				UAudioMixerBlueprintLibrary::SetSubmixEffectChainOverride(WorldContext, nullptr, { Preset.Get() }, 0.0f);
			});
			ExpectRaise(TEXT("ClearSubmixEffectChainOverride: SoundSubmix must not be None"), [this]()
			{
				UAudioMixerBlueprintLibrary::ClearSubmixEffectChainOverride(WorldContext, nullptr, 0.0f);
			});
		});

		It(TEXT("raise for a None preset"), [this]()
		{
			ExpectRaise(TEXT("AddSubmixEffect: SubmixEffectPreset must not be None"), [this]()
			{
				UAudioMixerBlueprintLibrary::AddSubmixEffect(WorldContext, Submix.Get(), nullptr);
			});
			ExpectRaise(TEXT("RemoveSubmixEffect: SubmixEffectPreset must not be None"), [this]()
			{
				UAudioMixerBlueprintLibrary::RemoveSubmixEffect(WorldContext, Submix.Get(), nullptr);
			});
			ExpectRaise(TEXT("ReplaceSubmixEffect: SubmixEffectPreset must not be None"), [this]()
			{
				UAudioMixerBlueprintLibrary::ReplaceSubmixEffect(WorldContext, Submix.Get(), 0, nullptr);
			});
		});

		It(TEXT("raise for a None preset through the deprecated RemoveSubmixEffectPreset too"), [this]()
		{
			ExpectRaise(TEXT("RemoveSubmixEffect: SubmixEffectPreset must not be None"), [this]()
			{
				PRAGMA_DISABLE_DEPRECATION_WARNINGS
				UAudioMixerBlueprintLibrary::RemoveSubmixEffectPreset(WorldContext, Submix.Get(), nullptr);
				PRAGMA_ENABLE_DEPRECATION_WARNINGS
			});
		});

		It(TEXT("raise for a negative chain index"), [this]()
		{
			ExpectRaise(TEXT("RemoveSubmixEffectAtIndex: SubmixChainIndex -1 must not be negative"), [this]()
			{
				UAudioMixerBlueprintLibrary::RemoveSubmixEffectAtIndex(WorldContext, Submix.Get(), -1);
			});
			ExpectRaise(TEXT("ReplaceSubmixEffect: SubmixChainIndex -1 must not be negative"), [this]()
			{
				UAudioMixerBlueprintLibrary::ReplaceSubmixEffect(WorldContext, Submix.Get(), -1, Preset.Get());
			});
		});

		It(TEXT("raise for an override with no presets"), [this]()
		{
			// Expected messages are matched by text, so both calls share one expectation.
			const FString Expected = TEXT("SetSubmixEffectChainOverride: SubmixEffectPresetChain must contain at least one preset");
			AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 4);
			TestTrue(TEXT("Only None presets raise"), CaptureErrors([this]()
			{
				UAudioMixerBlueprintLibrary::SetSubmixEffectChainOverride(WorldContext, Submix.Get(), { nullptr, nullptr }, 0.0f);
			}).Contains(Expected));
			TestTrue(TEXT("No presets raise"), CaptureErrors([this]()
			{
				UAudioMixerBlueprintLibrary::SetSubmixEffectChainOverride(WorldContext, Submix.Get(), {}, 0.0f);
			}).Contains(Expected));
		});

		It(TEXT("raise when applying to a submix that isn't running, but not when clearing or removing"), [this]()
		{
			if (!MixerDevice)
			{
				AddInfo(TEXT("No audio device, so nothing is running to check against."));
				return;
			}
			const FString Running = TEXT("isn't running on this audio device");
			ExpectRaise(TEXT("AddSubmixEffect: '") + Submix->GetPathName() + TEXT("' ") + Running, [this]()
			{
				UAudioMixerBlueprintLibrary::AddSubmixEffect(WorldContext, Submix.Get(), Preset.Get());
			});
			ExpectRaise(TEXT("ReplaceSubmixEffect: '") + Submix->GetPathName() + TEXT("' ") + Running, [this]()
			{
				UAudioMixerBlueprintLibrary::ReplaceSubmixEffect(WorldContext, Submix.Get(), 0, Preset.Get());
			});
			ExpectRaise(TEXT("SetSubmixEffectChainOverride: '") + Submix->GetPathName() + TEXT("' ") + Running, [this]()
			{
				UAudioMixerBlueprintLibrary::SetSubmixEffectChainOverride(WorldContext, Submix.Get(), { Preset.Get() }, 0.0f);
			});

			ExpectNoRaise(TEXT("RemoveSubmixEffect raised"), [this]()
			{
				UAudioMixerBlueprintLibrary::RemoveSubmixEffect(WorldContext, Submix.Get(), Preset.Get());
			});
			ExpectNoRaise(TEXT("RemoveSubmixEffectAtIndex raised"), [this]()
			{
				UAudioMixerBlueprintLibrary::RemoveSubmixEffectAtIndex(WorldContext, Submix.Get(), 0);
			});
			ExpectNoRaise(TEXT("ClearSubmixEffects raised"), [this]()
			{
				UAudioMixerBlueprintLibrary::ClearSubmixEffects(WorldContext, Submix.Get());
			});
			ExpectNoRaise(TEXT("ClearSubmixEffectChainOverride raised"), [this]()
			{
				UAudioMixerBlueprintLibrary::ClearSubmixEffectChainOverride(WorldContext, Submix.Get(), 0.0f);
			});
		});

		It(TEXT("raise when analysing a submix that isn't running, but not when stopping"), [this]()
		{
			if (!MixerDevice)
			{
				AddInfo(TEXT("No audio device, so nothing is running to check against."));
				return;
			}
			const FString NotRunning = TEXT("' isn't running on this audio device");
			ExpectNotRunning(TEXT("StartAnalyzingOutput"), TEXT("StartSpectrumAnalysis"), [this]()
			{
				UAudioMixerBlueprintLibrary::StartAnalyzingOutput(WorldContext, Submix.Get());
			});
			ExpectRaise(TEXT("GetMagnitudeForFrequencies: '") + Submix->GetPathName() + NotRunning, [this]()
			{
				TArray<float> Magnitudes;
				UAudioMixerBlueprintLibrary::GetMagnitudeForFrequencies(WorldContext, { 1000.0f }, Magnitudes, Submix.Get());
			});
			ExpectRaise(TEXT("GetPhaseForFrequencies: '") + Submix->GetPathName() + NotRunning, [this]()
			{
				TArray<float> Phases;
				UAudioMixerBlueprintLibrary::GetPhaseForFrequencies(WorldContext, { 1000.0f }, Phases, Submix.Get());
			});
			ExpectNoRaise(TEXT("StopAnalyzingOutput raised"), [this]()
			{
				UAudioMixerBlueprintLibrary::StopAnalyzingOutput(WorldContext, Submix.Get());
			});
		});

		It(TEXT("leave the Main Submix's analysis running when stopping a submix that isn't"), [this]()
		{
			if (!MixerDevice)
			{
				AddInfo(TEXT("No audio device; skipping."));
				return;
			}
			UAudioMixerBlueprintLibrary::StartAnalyzingOutput(WorldContext, nullptr);
			ON_SCOPE_EXIT
			{
				UAudioMixerBlueprintLibrary::StopAnalyzingOutput(WorldContext, nullptr);
				FlushAudioThread();
			};
			FlushAudioThread();
			if (!TestEqual(TEXT("Main Submix magnitudes"), ReadMagnitudes(nullptr), 2))
			{
				return;
			}

			UAudioMixerBlueprintLibrary::StopAnalyzingOutput(WorldContext, Submix.Get());
			FlushAudioThread();
			TestEqual(TEXT("Main Submix magnitudes after stopping another submix"), ReadMagnitudes(nullptr), 2);
		});

		It(TEXT("raise from the submix's own analysis functions when it isn't running, but not when stopping or removing"), [this]()
		{
			if (!MixerDevice)
			{
				AddInfo(TEXT("No audio device, so nothing is running to check against."));
				return;
			}
			ExpectNotRunning(TEXT("StartEnvelopeFollowing"), TEXT("StartEnvelopeFollowing"), [this]()
			{
				Submix->StartEnvelopeFollowing(WorldContext);
			});
			ExpectNotRunning(TEXT("AddEnvelopeFollowerDelegate"), TEXT("AddEnvelopeFollowerDelegate"), [this]()
			{
				Submix->AddEnvelopeFollowerDelegate(WorldContext, FOnSubmixEnvelopeBP());
			});
			ExpectNotRunning(TEXT("StartSpectralAnalysis"), TEXT("StartSpectrumAnalysis"), [this]()
			{
				Submix->StartSpectralAnalysis(WorldContext);
			});
			ExpectNotRunning(TEXT("AddSpectralAnalysisDelegate"), TEXT("AddSpectralAnalysisDelegate"), [this]()
			{
				Submix->AddSpectralAnalysisDelegate(WorldContext, {}, FOnSubmixSpectralAnalysisBP());
			});

			ExpectNoRaise(TEXT("StopEnvelopeFollowing raised"), [this]()
			{
				Submix->StopEnvelopeFollowing(WorldContext);
			});
			ExpectNoRaise(TEXT("RemoveEnvelopeFollowerDelegate raised"), [this]()
			{
				Submix->RemoveEnvelopeFollowerDelegate(WorldContext, FOnSubmixEnvelopeBP());
			});
			ExpectNoRaise(TEXT("StopSpectralAnalysis raised"), [this]()
			{
				Submix->StopSpectralAnalysis(WorldContext);
			});
			ExpectNoRaise(TEXT("RemoveSpectralAnalysisDelegate raised"), [this]()
			{
				Submix->RemoveSpectralAnalysisDelegate(WorldContext, FOnSubmixSpectralAnalysisBP());
			});
		});

		It(TEXT("leave the Main Submix's analysis running when the submix's own stop runs on one that isn't"), [this]()
		{
			if (!MixerDevice)
			{
				AddInfo(TEXT("No audio device; skipping."));
				return;
			}
			UAudioMixerBlueprintLibrary::StartAnalyzingOutput(WorldContext, nullptr);
			ON_SCOPE_EXIT
			{
				UAudioMixerBlueprintLibrary::StopAnalyzingOutput(WorldContext, nullptr);
				FlushAudioThread();
			};
			FlushAudioThread();
			if (!TestEqual(TEXT("Main Submix magnitudes"), ReadMagnitudes(nullptr), 2))
			{
				return;
			}

			Submix->StopSpectralAnalysis(WorldContext);
			FlushAudioThread();
			TestEqual(TEXT("Main Submix magnitudes after the submix's own stop"), ReadMagnitudes(nullptr), 2);
		});

		It(TEXT("warn rather than fall back to the Main Submix when the device starts on a submix that isn't running"), [this]()
		{
			if (!MixerDevice)
			{
				AddInfo(TEXT("No audio device; skipping."));
				return;
			}
			const Audio::FMixerSubmixPtr MainSubmix = MixerDevice->GetMasterSubmix().Pin();
			if (!TestTrue(TEXT("Main Submix"), MainSubmix.IsValid()))
			{
				return;
			}
			const bool bMainWasAnalyzing = MainSubmix->IsSpectrumAnalyzing();
			const bool bMainWasFollowing = MainSubmix->IsEnvelopeFollowing();
			const FString NotRunning = Submix->GetPathName() + TEXT("' isn't running on this audio device");
			for (const TCHAR* FunctionName : { TEXT("StartEnvelopeFollowing"), TEXT("AddEnvelopeFollowerDelegate"), TEXT("StartSpectrumAnalysis"), TEXT("AddSpectralAnalysisDelegate") })
			{
				AddExpectedMessagePlain(FString::Printf(TEXT("%s: '"), FunctionName) + NotRunning, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			}

			MixerDevice->StartEnvelopeFollowing(Submix.Get());
			MixerDevice->AddEnvelopeFollowerDelegate(Submix.Get(), FOnSubmixEnvelopeBP());
			MixerDevice->StartSpectrumAnalysis(Submix.Get(), FSoundSpectrumAnalyzerSettings());
			MixerDevice->AddSpectralAnalysisDelegate(Submix.Get(), FSoundSpectrumAnalyzerDelegateSettings(), FOnSubmixSpectralAnalysisBP());
			MixerDevice->RemoveEnvelopeFollowerDelegate(Submix.Get(), FOnSubmixEnvelopeBP());
			MixerDevice->RemoveSpectralAnalysisDelegate(Submix.Get(), FOnSubmixSpectralAnalysisBP());
			FlushAudioThread();

			TestEqual(TEXT("Main Submix analysing"), MainSubmix->IsSpectrumAnalyzing(), bMainWasAnalyzing);
			TestEqual(TEXT("Main Submix envelope following"), MainSubmix->IsEnvelopeFollowing(), bMainWasFollowing);
		});

		It(TEXT("stay silent when no audio device can be resolved"), [this]()
		{
			// A null world context is the one way to get no device here, and the engine warns about it.
			AddExpectedMessagePlain(TEXT("A null object was passed as a world context object"), ELogVerbosity::Warning,
				EAutomationExpectedMessageFlags::Contains, 2);
			ExpectNoRaise(TEXT("AddSubmixEffect raised"), [this]()
			{
				UAudioMixerBlueprintLibrary::AddSubmixEffect(nullptr, Submix.Get(), Preset.Get());
			});
			ExpectNoRaise(TEXT("ClearSubmixEffects raised"), [this]()
			{
				UAudioMixerBlueprintLibrary::ClearSubmixEffects(nullptr, Submix.Get());
			});
		});
	});

	Describe(TEXT("Recording"), [this]()
	{
		AfterEach([this]()
		{
			IFileManager::Get().DeleteDirectory(*GetBouncedPath(RecordingFolder), false /* bRequireExists */, true /* bTree */);
			IFileManager::Get().Delete(*GetBouncedPath(BlockingFile), false /* bRequireExists */, true /* bEvenReadOnly */, true /* bQuiet */);
		});

		It(TEXT("raise from the library when the world has no audio device"), [this]()
		{
			ScratchWorld.Reset(NewObject<UWorld>(GetTransientPackage()));
			ScratchWorld->bAllowAudioPlayback = false;
			const FString NoDevice = TEXT("'") + ScratchWorld->GetName() + TEXT("' has no audio device");

			// The library logs its own error, so the raise text is logged only by the raise.
			AddExpectedMessagePlain(TEXT("Output recording is an audio mixer only feature"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
			AddExpectedMessagePlain(TEXT("StartRecordingOutput: ") + NoDevice, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			AddExpectedMessagePlain(TEXT("StopRecordingOutput: ") + NoDevice, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			TestRaised(TEXT("StartRecordingOutput: ") + NoDevice, [this]()
			{
				UAudioMixerBlueprintLibrary::StartRecordingOutput(ScratchWorld.Get(), 1.0f);
			});
			TestRaised(TEXT("StopRecordingOutput: ") + NoDevice, [this]()
			{
				UAudioMixerBlueprintLibrary::StopRecordingOutput(ScratchWorld.Get(), EAudioRecordingExportType::WavFile, TEXT("Take"), RecordingFolder);
			});
		});

		It(TEXT("raise from the library and the submix for a None world context"), [this]()
		{
			const FString NoDevice = TEXT("'None' has no audio device");
			AddExpectedMessagePlain(TEXT("A null object was passed as a world context object"), ELogVerbosity::Warning,
				EAutomationExpectedMessageFlags::Contains, 4);
			AddExpectedMessagePlain(TEXT("Output recording is an audio mixer only feature"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
			// Once each from the library's raise, and the submix's log and raise.
			AddExpectedMessagePlain(TEXT("StartRecordingOutput: ") + NoDevice, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3);
			AddExpectedMessagePlain(TEXT("StopRecordingOutput: ") + NoDevice, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3);
			TestRaised(TEXT("StartRecordingOutput: ") + NoDevice, []()
			{
				UAudioMixerBlueprintLibrary::StartRecordingOutput(nullptr, 1.0f);
			});
			TestRaised(TEXT("StopRecordingOutput: ") + NoDevice, [this]()
			{
				UAudioMixerBlueprintLibrary::StopRecordingOutput(nullptr, EAudioRecordingExportType::WavFile, TEXT("Take"), RecordingFolder);
			});
			TestRaised(TEXT("StartRecordingOutput: ") + NoDevice, [this]()
			{
				Submix->StartRecordingOutput(NoWorldContext, 1.0f);
			});
			TestRaised(TEXT("StopRecordingOutput: ") + NoDevice, [this]()
			{
				Submix->StopRecordingOutput(NoWorldContext, EAudioRecordingExportType::WavFile, TEXT("Take"), RecordingFolder);
			});
		});

		It(TEXT("raise for a wav file name or path the bounce folder refuses"), [this]()
		{
			const FString Refused = TEXT("StopRecordingOutput: can't write wav file 'Take' in '..'");
			// The submix's own stop does nothing without an audio device.
			const int32 NumCalls = MixerDevice ? 2 : 1;
			AddExpectedMessagePlain(TEXT("Refusing to write wav file 'Take' in '..'"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, NumCalls);
			AddExpectedMessagePlain(Refused, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, NumCalls);
			TestRaised(Refused, [this]()
			{
				UAudioMixerBlueprintLibrary::StopRecordingOutput(WorldContext, EAudioRecordingExportType::WavFile, TEXT("Take"), TEXT(".."));
			});
			if (MixerDevice)
			{
				TestRaised(Refused, [this]()
				{
					Submix->StopRecordingOutput(WorldContext, EAudioRecordingExportType::WavFile, TEXT("Take"), TEXT(".."));
				});
			}
		});

		It(TEXT("only log while the RaiseScriptErrors killswitch is off"), [this]()
		{
			IConsoleVariable* RaiseErrors = IConsoleManager::Get().FindConsoleVariable(TEXT("au.SubmixRecording.RaiseScriptErrors"));
			if (!TestNotNull(TEXT("au.SubmixRecording.RaiseScriptErrors"), RaiseErrors))
			{
				return;
			}
			const bool bWasRaising = RaiseErrors->GetBool();
			RaiseErrors->Set(false, ECVF_SetByCode);
			ON_SCOPE_EXIT
			{
				RaiseErrors->Set(bWasRaising, ECVF_SetByCode);
			};

			AddExpectedMessagePlain(TEXT("A null object was passed as a world context object"), ELogVerbosity::Warning,
				EAutomationExpectedMessageFlags::Contains, 2);
			AddExpectedMessagePlain(TEXT("Output recording is an audio mixer only feature"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
			AddExpectedMessagePlain(TEXT("StartRecordingOutput: 'None' has no audio device"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			ExpectNoRaise(TEXT("Library StartRecordingOutput raised"), []()
			{
				UAudioMixerBlueprintLibrary::StartRecordingOutput(nullptr, 1.0f);
			});
			ExpectNoRaise(TEXT("Submix StartRecordingOutput raised"), [this]()
			{
				Submix->StartRecordingOutput(NoWorldContext, 1.0f);
			});
		});

		LatentIt(TEXT("raise when the wav file can't be written"), FTimespan::FromSeconds(20.0), [this](const FDoneDelegate& Done)
		{
			if (!MixerDevice)
			{
				AddInfo(TEXT("No audio device; skipping."));
				Done.Execute();
				return;
			}
			if (!TestTrue(TEXT("Blocking file written"), FFileHelper::SaveStringToFile(TEXT("Blocks the folder"), *GetBouncedPath(BlockingFile))))
			{
				Done.Execute();
				return;
			}

			const FString CantWrite = TEXT("StopRecordingOutput: couldn't write wav file 'Take' in '") + BlockedFolder + TEXT("'");
			AddExpectedMessagePlain(TEXT("Write to Wav File failed"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
			AddExpectedMessagePlain(CantWrite, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
			UAudioMixerBlueprintLibrary::StartRecordingOutput(WorldContext, 1.0f);
			AfterRendering([this, Done, CantWrite]()
			{
				TestRaised(CantWrite, [this]()
				{
					UAudioMixerBlueprintLibrary::StopRecordingOutput(WorldContext, EAudioRecordingExportType::WavFile, TEXT("Take"), BlockedFolder);
				});

				USoundSubmix* MainSubmix = &MixerDevice->GetMainSubmixObject();
				MainSubmix->StartRecordingOutput(WorldContext, 1.0f);
				AfterRendering([this, Done, CantWrite, MainSubmix]()
				{
					TestRaised(CantWrite, [this, MainSubmix]()
					{
						MainSubmix->StopRecordingOutput(WorldContext, EAudioRecordingExportType::WavFile, TEXT("Take"), BlockedFolder);
					});
					Done.Execute();
				});
			});
		});

		LatentIt(TEXT("write a recording to a wav file without raising"), FTimespan::FromSeconds(20.0), [this](const FDoneDelegate& Done)
		{
			if (!MixerDevice)
			{
				AddInfo(TEXT("No audio device; skipping."));
				Done.Execute();
				return;
			}

			UAudioMixerBlueprintLibrary::StartRecordingOutput(WorldContext, 1.0f);
			AfterRendering([this, Done]()
			{
				ExpectNoRaise(TEXT("Library StopRecordingOutput raised"), [this]()
				{
					UAudioMixerBlueprintLibrary::StopRecordingOutput(WorldContext, EAudioRecordingExportType::WavFile, TEXT("LibraryTake"), RecordingFolder);
				});

				USoundSubmix* MainSubmix = &MixerDevice->GetMainSubmixObject();
				MainSubmix->StartRecordingOutput(WorldContext, 1.0f);
				AfterRendering([this, Done, MainSubmix]()
				{
					ExpectNoRaise(TEXT("Submix StopRecordingOutput raised"), [this, MainSubmix]()
					{
						MainSubmix->StopRecordingOutput(WorldContext, EAudioRecordingExportType::WavFile, TEXT("SubmixTake"), RecordingFolder);
					});

					const FString LibraryFile = GetBouncedPath(RecordingFolder / TEXT("LibraryTake.wav"));
					const FString SubmixFile = GetBouncedPath(RecordingFolder / TEXT("SubmixTake.wav"));
					WhenTrue([LibraryFile, SubmixFile]()
						{
							return IFileManager::Get().FileExists(*LibraryFile) && IFileManager::Get().FileExists(*SubmixFile);
						},
						[this, Done](bool bWritten)
						{
							TestTrue(TEXT("Both wav files written"), bWritten);
							// The writers report back on a later tick; let them finish before the files are deleted.
							AfterRendering([Done]()
							{
								Done.Execute();
							});
						});
				});
			});
		});
	});

	Describe(TEXT("GetAudioDeviceRenderMode"), [this]()
	{
		It(TEXT("reports the render mode of the world's audio device"), [this]()
		{
			const FAudioDevice* Device = FAudioDeviceManager::GetAudioDeviceFromWorldContext(WorldContext);
			if (!Device)
			{
				AddInfo(TEXT("No audio device; skipping."));
				return;
			}

			const EAudioDeviceRenderMode Reported = UAudioMixerBlueprintLibrary::GetAudioDeviceRenderMode(WorldContext);
			TestEqual(TEXT("Render mode"), GetRenderModeName(Reported), GetRenderModeName(static_cast<EAudioDeviceRenderMode>(Device->GetRenderMode())));

			// The main device is created from the launch arguments; other devices can be requested in any mode.
			if (Device == FAudioDeviceManager::Get()->GetMainAudioDeviceRaw())
			{
				if (FParse::Param(FCommandLine::Get(), TEXT("DeterministicAudio")))
				{
					TestEqual(TEXT("Render mode under -DeterministicAudio"), GetRenderModeName(Reported), GetRenderModeName(EAudioDeviceRenderMode::Deterministic));
				}
				else if (FParse::Param(FCommandLine::Get(), TEXT("NonRealtimeAudio")))
				{
					TestEqual(TEXT("Render mode under -NonRealtimeAudio"), GetRenderModeName(Reported), GetRenderModeName(EAudioDeviceRenderMode::NonRealtime));
				}
			}
		});

		It(TEXT("reports a non-realtime and a deterministic device through a world bound to each"), [this]()
		{
			FAudioDeviceManager* DeviceManager = FAudioDeviceManager::Get();
			if (!DeviceManager)
			{
				AddInfo(TEXT("No audio device manager; skipping."));
				return;
			}

			// Creating and tearing down devices touches state that belongs to the audio thread.
			FAudioThreadSuspendContext AudioThreadSuspend;

			const TPair<Audio::EDeviceRenderMode, EAudioDeviceRenderMode> Modes[] =
			{
				{ Audio::EDeviceRenderMode::NonRealtime, EAudioDeviceRenderMode::NonRealtime },
				{ Audio::EDeviceRenderMode::Deterministic, EAudioDeviceRenderMode::Deterministic },
			};
			for (const TPair<Audio::EDeviceRenderMode, EAudioDeviceRenderMode>& Mode : Modes)
			{
				const FString ModeName = GetRenderModeName(Mode.Value);
				ScratchWorld.Reset(NewObject<UWorld>(GetTransientPackage()));
				// World initialization normally turns this on, and a world without it resolves to no audio device.
				ScratchWorld->bAllowAudioPlayback = true;

				FAudioDeviceParams Params;
				Params.AssociatedWorld = ScratchWorld.Get();
				Params.Scope = EAudioDeviceScope::Unique;
				Params.RenderMode = Mode.Key;
				FAudioDeviceHandle Device = DeviceManager->RequestAudioDevice(Params);
				if (TestTrue(*FString::Printf(TEXT("%s: created a device"), *ModeName), Device.IsValid()))
				{
					ScratchWorld->SetAudioDevice(Device);
					TestEqual(*FString::Printf(TEXT("%s: render mode"), *ModeName),
						GetRenderModeName(UAudioMixerBlueprintLibrary::GetAudioDeviceRenderMode(ScratchWorld.Get())), ModeName);
				}

				ScratchWorld->SetAudioDevice(FAudioDeviceHandle());
				Device.Reset();
				ScratchWorld.Reset();
			}
		});

		It(TEXT("raise when the world context has no audio device"), [this]()
		{
			ScratchWorld.Reset(NewObject<UWorld>(GetTransientPackage()));
			ScratchWorld->bAllowAudioPlayback = false;
			ExpectRaise(TEXT("GetAudioDeviceRenderMode: '") + ScratchWorld->GetName() + TEXT("' has no audio device"), [this]()
			{
				UAudioMixerBlueprintLibrary::GetAudioDeviceRenderMode(ScratchWorld.Get());
			});

			// The engine warns about a null world context before the function raises.
			AddExpectedMessagePlain(TEXT("A null object was passed as a world context object"), ELogVerbosity::Warning,
				EAutomationExpectedMessageFlags::Contains, 1);
			ExpectRaise(TEXT("GetAudioDeviceRenderMode: 'None' has no audio device"), []()
			{
				UAudioMixerBlueprintLibrary::GetAudioDeviceRenderMode(nullptr);
			});
		});
	});

	Describe(TEXT("Running submix"), [this]()
	{
		LatentBeforeEach([this](const FDoneDelegate& Done)
		{
			if (!MixerDevice)
			{
				Done.Execute();
				return;
			}
			MixerDevice->RegisterSoundSubmix(Submix.Get(), true /* bInit */);
			WhenTrue([this]() { return IsSubmixRunning(); }, [this, Done](bool bRunning)
			{
				TestTrue(TEXT("Submix registered"), bRunning);
				Done.Execute();
			});
		});

		It(TEXT("raises nothing for valid calls"), [this]()
		{
			if (!MixerDevice)
			{
				AddInfo(TEXT("No audio device; skipping."));
				return;
			}
			ExpectNoRaise(TEXT("AddSubmixEffect raised"), [this]()
			{
				UAudioMixerBlueprintLibrary::AddSubmixEffect(WorldContext, Submix.Get(), Preset.Get());
			});
			ExpectNoRaise(TEXT("ReplaceSubmixEffect raised"), [this]()
			{
				UAudioMixerBlueprintLibrary::ReplaceSubmixEffect(WorldContext, Submix.Get(), 0, OtherPreset.Get());
			});
			// Beyond the chain is a no-op on the audio render thread, which owns the chain.
			ExpectNoRaise(TEXT("RemoveSubmixEffectAtIndex raised"), [this]()
			{
				UAudioMixerBlueprintLibrary::RemoveSubmixEffectAtIndex(WorldContext, Submix.Get(), 5);
			});
			ExpectNoRaise(TEXT("RemoveSubmixEffect raised"), [this]()
			{
				UAudioMixerBlueprintLibrary::RemoveSubmixEffect(WorldContext, Submix.Get(), Preset.Get());
			});
			ExpectNoRaise(TEXT("SetSubmixEffectChainOverride raised"), [this]()
			{
				UAudioMixerBlueprintLibrary::SetSubmixEffectChainOverride(WorldContext, Submix.Get(), { nullptr, Preset.Get() }, 0.0f);
			});
			ExpectNoRaise(TEXT("ClearSubmixEffectChainOverride raised"), [this]()
			{
				UAudioMixerBlueprintLibrary::ClearSubmixEffectChainOverride(WorldContext, Submix.Get(), 0.0f);
			});
			ExpectNoRaise(TEXT("ClearSubmixEffects raised"), [this]()
			{
				UAudioMixerBlueprintLibrary::ClearSubmixEffects(WorldContext, Submix.Get());
			});
		});

		// A registered submix that never recorded has an empty buffer, unlike the Main Submix, which keeps its last recording.
		It(TEXT("raises when stopping a recording that was never started"), [this]()
		{
			if (!MixerDevice)
			{
				AddInfo(TEXT("No audio device; skipping."));
				return;
			}
			const FString NothingRecorded = TEXT("StopRecordingOutput: nothing was recorded from '") + Submix->GetPathName() + TEXT("'");
			AddExpectedMessagePlain(TEXT("No audio data. Did you call Start Recording Output?"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			// Once from the library's raise, which already warned in its own words, and twice from the submix's log and raise.
			AddExpectedMessagePlain(NothingRecorded, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3);
			TestRaised(NothingRecorded, [this]()
			{
				UAudioMixerBlueprintLibrary::StopRecordingOutput(WorldContext, EAudioRecordingExportType::WavFile, TEXT("Take"), RecordingFolder, Submix.Get());
			});
			TestRaised(NothingRecorded, [this]()
			{
				Submix->StopRecordingOutput(WorldContext, EAudioRecordingExportType::WavFile, TEXT("Take"), RecordingFolder);
			});
		});

		// Blueprints commonly start analysis on BeginPlay and read it every Tick, and the start is queued for the audio thread.
		It(TEXT("only warns when reading analysis that hasn't started"), [this]()
		{
			if (!MixerDevice)
			{
				AddInfo(TEXT("No audio device; skipping."));
				return;
			}
			AddExpectedMessagePlain(TEXT("Call StartSpectrumAnalysis before calling GetMagnitudeForFrequencies"), ELogVerbosity::Warning,
				EAutomationExpectedMessageFlags::Contains, 1);
			AddExpectedMessagePlain(TEXT("Call StartSpectrumAnalysis before calling GetPhaseForFrequencies"), ELogVerbosity::Warning,
				EAutomationExpectedMessageFlags::Contains, 1);
			TArray<float> Values = { -1.0f };
			ExpectNoRaise(TEXT("GetMagnitudeForFrequencies raised"), [this, &Values]()
			{
				UAudioMixerBlueprintLibrary::GetMagnitudeForFrequencies(WorldContext, { 1000.0f }, Values, Submix.Get());
			});
			ExpectNoRaise(TEXT("GetPhaseForFrequencies raised"), [this, &Values]()
			{
				UAudioMixerBlueprintLibrary::GetPhaseForFrequencies(WorldContext, { 1000.0f }, Values, Submix.Get());
			});
			TestEqual(TEXT("Output left alone"), Values, TArray<float>({ -1.0f }));
		});

		It(TEXT("lets the submix's own analysis functions start on it"), [this]()
		{
			if (!MixerDevice)
			{
				AddInfo(TEXT("No audio device; skipping."));
				return;
			}
			ON_SCOPE_EXIT
			{
				Submix->StopEnvelopeFollowing(WorldContext);
				Submix->StopSpectralAnalysis(WorldContext);
				FlushAudioThread();
			};
			ExpectNoRaise(TEXT("StartEnvelopeFollowing raised"), [this]()
			{
				Submix->StartEnvelopeFollowing(WorldContext);
			});
			ExpectNoRaise(TEXT("AddEnvelopeFollowerDelegate raised"), [this]()
			{
				Submix->AddEnvelopeFollowerDelegate(WorldContext, FOnSubmixEnvelopeBP());
			});
			ExpectNoRaise(TEXT("StartSpectralAnalysis raised"), [this]()
			{
				Submix->StartSpectralAnalysis(WorldContext);
			});
			ExpectNoRaise(TEXT("AddSpectralAnalysisDelegate raised"), [this]()
			{
				Submix->AddSpectralAnalysisDelegate(WorldContext, {}, FOnSubmixSpectralAnalysisBP());
			});
			FlushAudioThread();
			TestEqual(TEXT("Magnitudes"), ReadMagnitudes(Submix.Get()), 2);
		});

		It(TEXT("reads the submix's own analysis once started"), [this]()
		{
			if (!MixerDevice)
			{
				AddInfo(TEXT("No audio device; skipping."));
				return;
			}
			ExpectNoRaise(TEXT("StartAnalyzingOutput raised"), [this]()
			{
				UAudioMixerBlueprintLibrary::StartAnalyzingOutput(WorldContext, Submix.Get());
			});
			ON_SCOPE_EXIT
			{
				UAudioMixerBlueprintLibrary::StopAnalyzingOutput(WorldContext, Submix.Get());
				FlushAudioThread();
			};
			FlushAudioThread();

			TestEqual(TEXT("Magnitudes"), ReadMagnitudes(Submix.Get()), 2);
			TArray<float> Phases;
			ExpectNoRaise(TEXT("GetPhaseForFrequencies raised"), [this, &Phases]()
			{
				UAudioMixerBlueprintLibrary::GetPhaseForFrequencies(WorldContext, { 500.0f, 1000.0f }, Phases, Submix.Get());
			});
			TestEqual(TEXT("Phases"), Phases.Num(), 2);
		});

		LatentIt(TEXT("removes a replaced effect by its new preset"), [this](const FDoneDelegate& Done)
		{
			if (!MixerDevice)
			{
				AddInfo(TEXT("No audio device; skipping."));
				Done.Execute();
				return;
			}
			UAudioMixerBlueprintLibrary::AddSubmixEffect(WorldContext, Submix.Get(), Preset.Get());
			WhenTrue([this]() { return GetNumEffects() == 1; }, [this, Done](bool bAdded)
			{
				if (!TestTrue(TEXT("Effect added"), bAdded))
				{
					Done.Execute();
					return;
				}
				UAudioMixerBlueprintLibrary::ReplaceSubmixEffect(WorldContext, Submix.Get(), 0, OtherPreset.Get());
				UAudioMixerBlueprintLibrary::RemoveSubmixEffect(WorldContext, Submix.Get(), OtherPreset.Get());
				WhenTrue([this]() { return GetNumEffects() == 0; }, [this, Done](bool bRemoved)
				{
					TestTrue(TEXT("Replaced effect removed"), bRemoved);
					Done.Execute();
				});
			});
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
