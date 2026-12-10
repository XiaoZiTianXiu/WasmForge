// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include <limits>

#include "AssetCompilingManager.h"
#include "AssetToolsModule.h"
#include "AsyncFunctionResult/AsyncFunctionResultContext.h"
#include "AudioAnalysisSubsystem.h"
#include "AudioDevice.h"
#include "AudioDeviceManager.h"
#include "AudioEditorScriptingUtils.h"
#include "AudioSoundRenderer.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "Containers/Ticker.h"
#include "Editor.h"
#include "IAssetTools.h"
#include "Misc/NamePermissionList.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopedCVar.h"
#include "ObjectTools.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundCue.h"
#include "Sound/SoundNodeBranch.h"
#include "Sound/SoundNodeModulator.h"
#include "Sound/SoundNodeWavePlayer.h"
#include "Sound/SoundSubmix.h"
#include "Sound/SoundWave.h"
#include "SubmixEffects/AudioMixerSubmixEffectDynamicsProcessor.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

BEGIN_DEFINE_SPEC(
	FAudioRenderSoundsSpec,
	TEXT("Audio.Editor.AudioAnalysisSubsystem.RenderSounds"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	static constexpr int32 WaveSampleRate = 48000;
	static constexpr int32 BlockFrames = 256;
	static constexpr float ToneAmplitude = 0.25f;

	static inline const FString TestFolder = TEXT("/Game/AudioRenderSoundsSpec");

	UAudioAnalysisSubsystem* Subsystem = nullptr;
	TArray<TWeakObjectPtr<UObject>> Created;

	struct FRendered
	{
		TArray<float> Samples;
		int32 NumChannels = 0;
		int32 SampleRate = 0;

		int32 NumFrames() const
		{
			return NumChannels > 0 ? Samples.Num() / NumChannels : 0;
		}
	};

	static float Tone(int32 Frame)
	{
		return ToneAmplitude * static_cast<float>(FMath::Sin(UE_DOUBLE_TWO_PI * 1000.0 * Frame / WaveSampleRate));
	}

	// A mono wave made the way RenderSounds makes its own, in the transient package or, with a folder, as an asset.
	USoundWave* MakeWave(float Seconds, TFunctionRef<float(int32)> Sample, const FString& Folder = FString())
	{
		TArray<float> Samples;
		Samples.SetNumUninitialized(FMath::RoundToInt32(Seconds * WaveSampleRate));
		for (int32 Frame = 0; Frame < Samples.Num(); ++Frame)
		{
			Samples[Frame] = Sample(Frame);
		}

		UObject* Outer = GetTransientPackage();
		FName Name = MakeUniqueObjectName(Outer, USoundWave::StaticClass(), TEXT("SW_RenderSoundsSpec"));
		EObjectFlags Flags = RF_Transient;
		if (!Folder.IsEmpty())
		{
			const FString PackageName = Folder / FString::Printf(TEXT("SW_RenderSoundsSpec_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short));
			Outer = CreatePackage(*PackageName);
			Name = FName(*FPackageName::GetLongPackageAssetName(PackageName));
			Flags = RF_Public | RF_Standalone;
		}

		FString Problem;
		USoundWave* Wave = Audio::AnalysisSubsystem::CreateSoundWave(*Outer, Name, Flags, Samples, 1, WaveSampleRate, Problem);
		TestEqual(TEXT("Wave creation problem"), Problem, FString());
		if (Wave)
		{
			Created.Add(Wave);
		}
		return Wave;
	}

	USoundWave* MakeToneWave(float Seconds, const FString& Folder = FString())
	{
		return MakeWave(Seconds, [](int32 Frame) { return Tone(Frame); }, Folder);
	}

	USoundWave* MakeSilentLoop()
	{
		USoundWave* Wave = MakeWave(0.25f, [](int32) { return 0.f; });
		if (Wave)
		{
			Wave->bLooping = true;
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

	USoundNodeWavePlayer* NewWavePlayer(USoundCue& Cue, USoundWave& Wave)
	{
		USoundNodeWavePlayer* WavePlayer = NewObject<USoundNodeWavePlayer>(&Cue);
		WavePlayer->SetSoundWave(&Wave);
		WavePlayer->bLooping = Wave.bLooping;
		Cue.AllNodes.Add(WavePlayer);
		return WavePlayer;
	}

	// Built without the cue editor's graph, which playback doesn't need.
	USoundCue* MakeHalfVolumeCue(USoundWave& Wave)
	{
		USoundCue* Cue = NewTransient<USoundCue>();
		Cue->VolumeMultiplier = 1.f;
		USoundNodeModulator* Modulator = NewObject<USoundNodeModulator>(Cue);
		Modulator->VolumeMin = 0.5f;
		Modulator->VolumeMax = 0.5f;
		Modulator->PitchMin = 1.f;
		Modulator->PitchMax = 1.f;
		Modulator->ChildNodes.Add(NewWavePlayer(*Cue, Wave));
		Cue->FirstNode = Modulator;
		Cue->AllNodes.Add(Modulator);
		Cue->CacheAggregateValues();
		return Cue;
	}

	// Plays Tone while the bool parameter Play is true, and a silent loop otherwise, so the cue keeps playing either way.
	USoundCue* MakeBranchCue(USoundWave& Tone, USoundWave& SilentLoop)
	{
		USoundCue* Cue = NewTransient<USoundCue>();
		USoundNodeBranch* Branch = NewObject<USoundNodeBranch>(Cue);
		Branch->BoolParameterName = TEXT("Play");
		Branch->ChildNodes.Add(NewWavePlayer(*Cue, Tone));
		Branch->ChildNodes.Add(NewWavePlayer(*Cue, SilentLoop));
		Branch->ChildNodes.Add(NewWavePlayer(*Cue, SilentLoop));
		Cue->FirstNode = Branch;
		Cue->AllNodes.Add(Branch);
		Cue->CacheAggregateValues();
		return Cue;
	}

	bool ReadWave(USoundWave* Wave, FRendered& Out)
	{
		if (!Wave)
		{
			AddError(TEXT("No rendered wave"));
			return false;
		}
		TArray<uint8> Pcm16;
		uint32 SampleRate = 0;
		uint16 NumChannels = 0;
		if (!TestTrue(TEXT("Read the rendered wave's audio"), Wave->GetImportedSoundWaveData(Pcm16, SampleRate, NumChannels)))
		{
			return false;
		}
		Out.NumChannels = NumChannels;
		Out.SampleRate = static_cast<int32>(SampleRate);
		const int16* Pcm = reinterpret_cast<const int16*>(Pcm16.GetData());
		Out.Samples.SetNumUninitialized(Pcm16.Num() / sizeof(int16));
		for (int32 Index = 0; Index < Out.Samples.Num(); ++Index)
		{
			Out.Samples[Index] = Pcm[Index] / 32768.f;
		}
		TestEqual(TEXT("Wave's channel count"), Wave->NumChannels, static_cast<int32>(NumChannels));
		return TestTrue(TEXT("Rendered audio"), Out.NumFrames() > 0);
	}

	// Returns INDEX_NONE if Render is silent from StartFrame on.
	static int32 FindFirstNonZeroFrame(const FRendered& Render, int32 StartFrame = 0)
	{
		for (int32 Index = StartFrame * Render.NumChannels; Index < Render.Samples.Num(); ++Index)
		{
			if (Render.Samples[Index] != 0.f)
			{
				return Index / Render.NumChannels;
			}
		}
		return INDEX_NONE;
	}

	static float Peak(const FRendered& Render, int32 Channel)
	{
		float Max = 0.f;
		for (int32 Index = Channel; Index < Render.Samples.Num(); Index += Render.NumChannels)
		{
			Max = FMath::Max(Max, FMath::Abs(Render.Samples[Index]));
		}
		return Max;
	}

	static double Energy(const FRendered& Render, int32 Channel)
	{
		double Sum = 0.0;
		for (int32 Index = Channel; Index < Render.Samples.Num(); Index += Render.NumChannels)
		{
			Sum += static_cast<double>(Render.Samples[Index]) * Render.Samples[Index];
		}
		return Sum;
	}

	// RaiseScriptError only reports from inside a script frame, which a direct C++ call doesn't have.
	static FString CaptureErrors(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}

	UAudioRenderResult* Start(const TArray<USoundBase*>& Sounds, const FAudioRenderSettings& Settings, const FString& Folder = FString())
	{
		UAudioRenderResult* Result = nullptr;
		const FString Raised = CaptureErrors([this, &Result, &Sounds, &Settings, &Folder]()
		{
			Result = Subsystem->RenderSounds(Sounds, Settings, Folder);
		});
		TestEqual(TEXT("Raised error"), Raised, FString());
		TestNotNull(TEXT("Result"), Result);
		return Result;
	}

	// Calls OnComplete with the completed result, then Done.
	static void WhenComplete(UAudioRenderResult* Result, const FDoneDelegate& Done, TFunction<void(UAudioRenderResult&)>&& OnComplete)
	{
		if (!Result)
		{
			Done.Execute();
			return;
		}

		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[StrongResult = TStrongObjectPtr<UAudioRenderResult>(Result), Done, OnComplete = MoveTemp(OnComplete)](float)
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

	// Renders Sounds and calls Check with the waves, failing if the call raised or the result has an error.
	void Render(const TArray<USoundBase*>& Sounds, const FAudioRenderSettings& Settings, const FString& Folder, const FDoneDelegate& Done, TFunction<void(const TArray<USoundWave*>&)>&& Check)
	{
		if (Sounds.Contains(nullptr))
		{
			Done.Execute();
			return;
		}
		WhenComplete(Start(Sounds, Settings, Folder), Done, [this, Expected = Sounds.Num(), Check = MoveTemp(Check)](UAudioRenderResult& Result)
		{
			for (USoundWave* Wave : Result.Value)
			{
				Created.Add(Wave);
			}
			TestEqual(TEXT("Result error"), Result.Error, FString());
			if (TestEqual(TEXT("Number of waves"), Result.Value.Num(), Expected))
			{
				TArray<USoundWave*> Waves(Result.Value);
				Check(Waves);
			}
		});
	}

	void RenderOne(USoundBase* Sound, const FAudioRenderSettings& Settings, const FDoneDelegate& Done, TFunction<void(const FRendered&)>&& Check)
	{
		Render({ Sound }, Settings, FString(), Done, [this, Check = MoveTemp(Check)](const TArray<USoundWave*>& Waves)
		{
			FRendered Rendered;
			if (ReadWave(Waves[0], Rendered))
			{
				Check(Rendered);
			}
		});
	}

	// Expects the result to fail with an error that contains each of Expected.
	void ExpectFailure(const TArray<USoundBase*>& Sounds, const FAudioRenderSettings& Settings, const FString& Folder, const FDoneDelegate& Done, TArray<FString> Expected)
	{
		if (Sounds.Contains(nullptr))
		{
			Done.Execute();
			return;
		}
		WhenComplete(Start(Sounds, Settings, Folder), Done, [this, Expected = MoveTemp(Expected)](UAudioRenderResult& Result)
		{
			ExpectParts(Result.Error, Expected);
			TestTrue(TEXT("No waves"), Result.Value.IsEmpty());
		});
	}

	// Kept free of the expected text, which AddExpectedMessagePlain would otherwise match against a failure message.
	void ExpectParts(const FString& Message, const TArray<FString>& Expected)
	{
		for (int32 Index = 0; Index < Expected.Num(); ++Index)
		{
			if (!Message.Contains(Expected[Index]))
			{
				AddError(FString::Printf(TEXT("The error lacks expected part %d. It was: %s"), Index, *Message));
			}
		}
	}

	void ExpectRaise(const TArray<USoundBase*>& Sounds, const FAudioRenderSettings& Settings, const TArray<FString>& Expected, const FString& Folder = FString())
	{
		AddExpectedMessagePlain(Expected[0], ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		UAudioRenderResult* Result = nullptr;
		const FString Raised = CaptureErrors([this, &Result, &Sounds, &Settings, &Folder]()
		{
			Result = Subsystem->RenderSounds(Sounds, Settings, Folder);
		});
		TestNull(TEXT("Result"), Result);
		ExpectParts(Raised, Expected);
	}

	static FAudioRenderParameterEvent MakeEvent(float TimeSeconds, FAudioParameter&& Parameter)
	{
		FAudioRenderParameterEvent Event;
		Event.TimeSeconds = TimeSeconds;
		Event.Parameter = MoveTemp(Parameter);
		return Event;
	}

	static FString DisplayPath(const UObject* Object)
	{
		return UE::Audio::EditorScripting::ToDisplayPath(Object);
	}

	// Sets the render budget to 0 until the returned delegate (and every copy of it) is gone, so each render runs one
	// block per editor tick, with the engine's tick between every two of its blocks.
	static FDoneDelegate WithOneBlockPerTick(const FDoneDelegate& Done)
	{
		TSharedRef<FScopedCVar<float>> NoBudget = MakeShared<FScopedCVar<float>>(TEXT("au.AudioAnalysis.RenderBudgetMs"), 0.f);
		return FDoneDelegate::CreateLambda([NoBudget, Done]()
		{
			Done.Execute();
		});
	}

END_DEFINE_SPEC(FAudioRenderSoundsSpec)

void FAudioRenderSoundsSpec::Define()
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
				if (Live->IsAsset() && Live->GetOutermost() != GetTransientPackage())
				{
					ToDelete.Add(Live);
				}
				else
				{
					Live->MarkAsGarbage();
				}
			}
		}
		// Deleting also clears the editor's preview components, even for an empty list.
		if (!ToDelete.IsEmpty())
		{
			FAssetCompilingManager::Get().FinishCompilationForObjects(ToDelete);
			ObjectTools::ForceDeleteObjects(ToDelete, false /* bShowConfirmation */);
		}
		Created.Reset();
	});

	LatentIt(TEXT("renders a wave until it finishes, starting in the first block"), [this](const FDoneDelegate& Done)
	{
		USoundWave* Wave = MakeToneWave(0.5f);
		RenderOne(Wave, FAudioRenderSettings(), Done, [this](const FRendered& Rendered)
		{
			const int32 ToneFrames = Rendered.SampleRate / 2;
			TestTrue(FString::Printf(TEXT("Rendered %d frames: the tone's %d, rounded up to whole blocks plus at most two more"), Rendered.NumFrames(), ToneFrames),
				Rendered.NumFrames() >= ToneFrames && Rendered.NumFrames() <= ToneFrames + 3 * BlockFrames);
			const int32 FirstNonZero = FindFirstNonZeroFrame(Rendered);
			TestTrue(FString::Printf(TEXT("Starts in the first block (first non-zero frame: %d)"), FirstNonZero), FirstNonZero >= 0 && FirstNonZero < BlockFrames);
			TestTrue(TEXT("Audible"), Peak(Rendered, 0) > 0.05f);
		});
	});

	LatentIt(TEXT("makes transient waves named after the sound"), [this](const FDoneDelegate& Done)
	{
		USoundWave* Wave = MakeToneWave(0.1f);
		if (!Wave)
		{
			Done.Execute();
			return;
		}
		Render({ Wave }, FAudioRenderSettings(), FString(), Done, [this, Expected = FString::Printf(TEXT("R_%s"), *Wave->GetName())](const TArray<USoundWave*>& Waves)
		{
			TestEqual(TEXT("In the transient package"), Waves[0]->GetOutermost(), GetTransientPackage());
			TestTrue(FString::Printf(TEXT("'%s' starts with the sound's render name"), *Waves[0]->GetName()), Waves[0]->GetName().StartsWith(Expected));
		});
	});

	LatentIt(TEXT("renders exactly DurationSeconds of a looping wave, then TailSeconds after stopping it"), [this](const FDoneDelegate& Done)
	{
		USoundWave* Wave = MakeToneWave(0.25f);
		if (Wave)
		{
			Wave->bLooping = true;
		}
		FAudioRenderSettings Settings;
		Settings.DurationSeconds = 1.f;
		Settings.TailSeconds = 0.5f;
		// The project's main submix effects could have a tail of their own.
		Settings.bBypassMainSubmixEffects = true;
		RenderOne(Wave, Settings, Done, [this](const FRendered& Rendered)
		{
			TestEqual(TEXT("Frames"), Rendered.NumFrames(), FMath::RoundToInt32(1.5f * Rendered.SampleRate));
			const int32 SilentFrom = FMath::RoundToInt32(1.1f * Rendered.SampleRate);
			TestEqual(TEXT("First non-zero frame of the tail, 0.1 s after the stop (-1 means silent)"), FindFirstNonZeroFrame(Rendered, SilentFrom), INDEX_NONE);
			TestTrue(TEXT("Plays up to the stop"), FindFirstNonZeroFrame(Rendered, Rendered.SampleRate - BlockFrames) != INDEX_NONE);
		});
	});

	LatentIt(TEXT("keeps DurationSeconds when the sound finishes earlier"), [this](const FDoneDelegate& Done)
	{
		FAudioRenderSettings Settings;
		Settings.DurationSeconds = 0.75f;
		RenderOne(MakeToneWave(0.25f), Settings, Done, [this](const FRendered& Rendered)
		{
			TestEqual(TEXT("Frames"), Rendered.NumFrames(), FMath::RoundToInt32(0.75f * Rendered.SampleRate));
		});
	});

	LatentIt(TEXT("renders the same samples every time, in input order"), [this](const FDoneDelegate& Done)
	{
		USoundWave* Long = MakeToneWave(0.5f);
		USoundWave* Short = MakeToneWave(0.1f);
		Render({ Long, Short, Long }, FAudioRenderSettings(), FString(), Done, [this](const TArray<USoundWave*>& Waves)
		{
			FRendered First;
			FRendered Second;
			FRendered Third;
			if (ReadWave(Waves[0], First) && ReadWave(Waves[1], Second) && ReadWave(Waves[2], Third))
			{
				TestTrue(TEXT("The short sound's render is the shorter"), Second.NumFrames() < First.NumFrames());
				if (TestEqual(TEXT("Both renders of the same sound have the same channels"), Third.NumChannels, First.NumChannels)
					&& TestEqual(TEXT("Both renders of the same sound have the same length"), Third.NumFrames(), First.NumFrames()))
				{
					TestTrue(TEXT("Both renders of the same sound are bit-identical"), First.Samples == Third.Samples);
				}
			}
		});
	});

	LatentIt(TEXT("plays a Sound Cue through its nodes"), [this](const FDoneDelegate& Done)
	{
		USoundWave* Wave = MakeToneWave(0.5f);
		USoundCue* Cue = Wave ? MakeHalfVolumeCue(*Wave) : nullptr;
		// The project's main submix effects could change the level ratio (a compressor would).
		FAudioRenderSettings Settings;
		Settings.bBypassMainSubmixEffects = true;
		Render({ Wave, Cue }, Settings, FString(), Done, [this](const TArray<USoundWave*>& Waves)
		{
			FRendered Direct;
			FRendered ThroughCue;
			if (ReadWave(Waves[0], Direct) && ReadWave(Waves[1], ThroughCue))
			{
				TestEqual(TEXT("The cue's modulator halves the level"), Peak(ThroughCue, 0) / Peak(Direct, 0), 0.5f, 0.01f);
			}
		});
	});

	LatentIt(TEXT("applies Parameters before the sound plays"), [this](const FDoneDelegate& Done)
	{
		USoundWave* ToneWave = MakeToneWave(0.5f);
		USoundWave* SilentLoop = MakeSilentLoop();
		USoundCue* Cue = ToneWave && SilentLoop ? MakeBranchCue(*ToneWave, *SilentLoop) : nullptr;
		FAudioRenderSettings Settings;
		Settings.DurationSeconds = 0.25f;
		Settings.Parameters.Add(FAudioParameter(TEXT("Play"), true));
		RenderOne(Cue, Settings, Done, [this](const FRendered& Rendered)
		{
			const int32 FirstNonZero = FindFirstNonZeroFrame(Rendered);
			TestTrue(FString::Printf(TEXT("The tone starts in the first block (first non-zero frame: %d)"), FirstNonZero), FirstNonZero >= 0 && FirstNonZero < BlockFrames);
		});
	});

	LatentIt(TEXT("applies a parameter event at the start of the block that contains its time"), [this](const FDoneDelegate& Done)
	{
		USoundWave* ToneWave = MakeToneWave(0.5f);
		USoundWave* SilentLoop = MakeSilentLoop();
		USoundCue* Cue = ToneWave && SilentLoop ? MakeBranchCue(*ToneWave, *SilentLoop) : nullptr;
		FAudioRenderSettings Settings;
		Settings.DurationSeconds = 1.f;
		Settings.ParameterEvents.Add(MakeEvent(0.5f, FAudioParameter(TEXT("Play"), true)));
		Settings.Parameters.Add(FAudioParameter(TEXT("Play"), false));
		RenderOne(Cue, Settings, Done, [this](const FRendered& Rendered)
		{
			const int32 EventFrame = Rendered.SampleRate / 2;
			const int32 EventBlockStart = EventFrame / BlockFrames * BlockFrames;
			const int32 FirstNonZero = FindFirstNonZeroFrame(Rendered);
			TestTrue(FString::Printf(TEXT("The tone starts in the block from frame %d (first non-zero frame: %d)"), EventBlockStart, FirstNonZero),
				FirstNonZero >= EventBlockStart && FirstNonZero < EventBlockStart + BlockFrames);
		});
	});

	// The render's device is left out of the engine's per-tick device update; otherwise that update would land between
	// the render's own update and render calls and hold back the commands that start a sound or apply an event.
	LatentIt(TEXT("starts a sound in the first block when every block is in its own editor tick"), FTimespan::FromSeconds(60.0), [this](const FDoneDelegate& Done)
	{
		USoundWave* Wave = MakeToneWave(0.25f);
		RenderOne(Wave, FAudioRenderSettings(), WithOneBlockPerTick(Done), [this](const FRendered& Rendered)
		{
			const int32 FirstNonZero = FindFirstNonZeroFrame(Rendered);
			TestTrue(FString::Printf(TEXT("Starts in the first block (first non-zero frame: %d)"), FirstNonZero), FirstNonZero >= 0 && FirstNonZero < BlockFrames);
		});
	});

	LatentIt(TEXT("applies a parameter event in its block when every block is in its own editor tick"), FTimespan::FromSeconds(60.0), [this](const FDoneDelegate& Done)
	{
		USoundWave* ToneWave = MakeToneWave(0.25f);
		USoundWave* SilentLoop = MakeSilentLoop();
		USoundCue* Cue = ToneWave && SilentLoop ? MakeBranchCue(*ToneWave, *SilentLoop) : nullptr;
		FAudioRenderSettings Settings;
		Settings.DurationSeconds = 0.5f;
		Settings.ParameterEvents.Add(MakeEvent(0.25f, FAudioParameter(TEXT("Play"), true)));
		Settings.Parameters.Add(FAudioParameter(TEXT("Play"), false));
		RenderOne(Cue, Settings, WithOneBlockPerTick(Done), [this](const FRendered& Rendered)
		{
			const int32 EventBlockStart = Rendered.SampleRate / 4 / BlockFrames * BlockFrames;
			const int32 FirstNonZero = FindFirstNonZeroFrame(Rendered);
			TestTrue(FString::Printf(TEXT("The tone starts in the block from frame %d (first non-zero frame: %d)"), EventBlockStart, FirstNonZero),
				FirstNonZero >= EventBlockStart && FirstNonZero < EventBlockStart + BlockFrames);
		});
	});

	LatentIt(TEXT("applies parameter events in one frame in time order, not list order"), [this](const FDoneDelegate& Done)
	{
		USoundWave* ToneWave = MakeToneWave(0.25f);
		USoundWave* SilentLoop = MakeSilentLoop();
		USoundCue* Cue = ToneWave && SilentLoop ? MakeBranchCue(*ToneWave, *SilentLoop) : nullptr;
		FAudioRenderSettings Settings;
		Settings.DurationSeconds = 0.5f;
		Settings.Parameters.Add(FAudioParameter(TEXT("Play"), false));
		// Both fall in the frame at 0.25 s at 48 kHz and at 44.1 kHz; the later one is listed first.
		Settings.ParameterEvents.Add(MakeEvent(0.25f + 15e-6f, FAudioParameter(TEXT("Play"), true)));
		Settings.ParameterEvents.Add(MakeEvent(0.25f + 5e-6f, FAudioParameter(TEXT("Play"), false)));
		RenderOne(Cue, Settings, Done, [this](const FRendered& Rendered)
		{
			const int32 EventBlockStart = Rendered.SampleRate / 4 / BlockFrames * BlockFrames;
			const int32 FirstNonZero = FindFirstNonZeroFrame(Rendered);
			TestTrue(FString::Printf(TEXT("The later event wins: the tone starts in the block from frame %d (first non-zero frame: %d)"), EventBlockStart, FirstNonZero),
				FirstNonZero >= EventBlockStart && FirstNonZero < EventBlockStart + BlockFrames);
		});
	});

	LatentIt(TEXT("applies a parameter event just before DurationSeconds"), [this](const FDoneDelegate& Done)
	{
		USoundWave* ToneWave = MakeToneWave(0.5f);
		USoundWave* SilentLoop = MakeSilentLoop();
		USoundCue* Cue = ToneWave && SilentLoop ? MakeBranchCue(*ToneWave, *SilentLoop) : nullptr;
		FAudioRenderSettings Settings;
		Settings.DurationSeconds = 0.5f;
		// In the block that ends past DurationSeconds, which is where the sound stops.
		Settings.ParameterEvents.Add(MakeEvent(0.499f, FAudioParameter(TEXT("Play"), true)));
		Settings.Parameters.Add(FAudioParameter(TEXT("Play"), false));
		RenderOne(Cue, Settings, Done, [this](const FRendered& Rendered)
		{
			const int32 EventBlockStart = FMath::FloorToInt32(0.499f * Rendered.SampleRate) / BlockFrames * BlockFrames;
			const int32 FirstNonZero = FindFirstNonZeroFrame(Rendered);
			TestTrue(FString::Printf(TEXT("The tone starts in the block from frame %d (first non-zero frame: %d)"), EventBlockStart, FirstNonZero),
				FirstNonZero >= EventBlockStart && FirstNonZero < EventBlockStart + BlockFrames);
		});
	});

	LatentIt(TEXT("pans a spatialized sound toward its source"), [this](const FDoneDelegate& Done)
	{
		USoundWave* Wave = MakeToneWave(0.5f);
		if (Wave)
		{
			USoundAttenuation* Attenuation = NewTransient<USoundAttenuation>();
			Attenuation->Attenuation.bSpatialize = true;
			Attenuation->Attenuation.bAttenuate = false;
			Wave->AttenuationSettings = Attenuation;
		}
		FAudioRenderSettings Settings;
		Settings.bSpatialize = true;
		// The listener faces +X, so +Y is to its right.
		Settings.SourceTransform = FTransform(FVector(0.0, 500.0, 0.0));
		RenderOne(Wave, Settings, Done, [this](const FRendered& Rendered)
		{
			if (TestEqual(TEXT("Channels"), Rendered.NumChannels, 2))
			{
				TestTrue(TEXT("The right channel has more than four times the left's energy"), Energy(Rendered, 1) > 4.0 * Energy(Rendered, 0));
			}
		});
	});

	LatentIt(TEXT("captures after the main submix effects unless they're bypassed"), [this](const FDoneDelegate& Done)
	{
		FAudioDevice* MainDevice = FAudioDeviceManager::Get() ? FAudioDeviceManager::Get()->GetMainAudioDeviceRaw() : nullptr;
		USoundWave* Wave = MakeToneWave(0.5f);
		if (!MainDevice || !Wave)
		{
			TestNotNull(TEXT("Main audio device"), MainDevice);
			Done.Execute();
			return;
		}

		// A private device builds its main submix's effects from the submix asset when it's created, so this reaches only
		// the renders' devices. The test's effect replaces the project's own, so they don't change the expected level, and
		// the chain is restored once both renders are done.
		USoundSubmix& MainSubmix = MainDevice->GetMainSubmixObject();
		USubmixEffectDynamicsProcessorPreset* Quieter = NewTransient<USubmixEffectDynamicsProcessorPreset>();
		FSubmixEffectDynamicsProcessorSettings QuieterSettings;
		QuieterSettings.ThresholdDb = 0.f;
		QuieterSettings.OutputGainDb = -12.f;
		// The preset's first effect instance copies Settings, so SetSettings, which updates only live instances, is too early.
		Quieter->Settings = QuieterSettings;
		TArray<TObjectPtr<USoundEffectSubmixPreset>> ProjectChain = MoveTemp(MainSubmix.SubmixEffectChain);
		MainSubmix.SubmixEffectChain.Add(Quieter);

		FAudioRenderSettings WithEffects;
		FAudioRenderSettings Bypassed;
		Bypassed.bBypassMainSubmixEffects = true;
		UAudioRenderResult* WithEffectsResult = Start({ Wave }, WithEffects);
		UAudioRenderResult* BypassedResult = Start({ Wave }, Bypassed);

		// Each render creates its device on the subsystem's next tick.
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[this, Done, Submix = TStrongObjectPtr<USoundSubmix>(&MainSubmix), Quieter = TStrongObjectPtr<USubmixEffectDynamicsProcessorPreset>(Quieter), ProjectChain = MoveTemp(ProjectChain),
				WithEffectsResult = TStrongObjectPtr<UAudioRenderResult>(WithEffectsResult), BypassedResult = TStrongObjectPtr<UAudioRenderResult>(BypassedResult)](float)
			{
				const bool bBothStarted = WithEffectsResult.IsValid() && BypassedResult.IsValid();
				if (bBothStarted && !(WithEffectsResult->bIsComplete && BypassedResult->bIsComplete))
				{
					return true;
				}
				Submix->SubmixEffectChain = ProjectChain;

				FRendered WithEffectsRender;
				FRendered BypassedRender;
				if (bBothStarted
					&& TestEqual(TEXT("Result error"), WithEffectsResult->Error, FString())
					&& TestEqual(TEXT("Bypassed result error"), BypassedResult->Error, FString())
					&& TestEqual(TEXT("Waves rendered"), WithEffectsResult->Value.Num(), 1)
					&& TestEqual(TEXT("Bypassed waves rendered"), BypassedResult->Value.Num(), 1)
					&& ReadWave(WithEffectsResult->Value[0], WithEffectsRender)
					&& ReadWave(BypassedResult->Value[0], BypassedRender))
				{
					TestEqual(TEXT("The main submix's -12 dB output gain applies only without the bypass"), Peak(BypassedRender, 0) / Peak(WithEffectsRender, 0), 3.98f, 0.1f);
				}
				Done.Execute();
				return false;
			}));
	});

	LatentIt(TEXT("creates assets in DestinationFolder, numbering a taken name"), [this](const FDoneDelegate& Done)
	{
		USoundWave* Wave = MakeToneWave(0.1f);
		if (!Wave)
		{
			Done.Execute();
			return;
		}
		const FString Expected = TestFolder / FString::Printf(TEXT("R_%s"), *Wave->GetName());
		Render({ Wave, Wave }, FAudioRenderSettings(), TestFolder, Done, [this, Expected](const TArray<USoundWave*>& Waves)
		{
			TestEqual(TEXT("First wave's package"), Waves[0]->GetOutermost()->GetName(), Expected);
			TestEqual(TEXT("Second wave's package"), Waves[1]->GetOutermost()->GetName(), Expected + TEXT("_2"));
			TestTrue(TEXT("The first wave is an asset"), Waves[0]->IsAsset());
			TestTrue(TEXT("Its package needs saving"), Waves[0]->GetOutermost()->IsDirty());
		});
	});

	LatentIt(TEXT("completes an empty batch with no waves"), [this](const FDoneDelegate& Done)
	{
		Render({}, FAudioRenderSettings(), FString(), Done, [](const TArray<USoundWave*>&) {});
	});

	LatentIt(TEXT("fails the result naming a sound that doesn't play, keeping the assets already made"), [this](const FDoneDelegate& Done)
	{
		USoundWave* Wave = MakeToneWave(0.1f);
		USoundCue* Empty = NewTransient<USoundCue>();
		if (!Wave)
		{
			Done.Execute();
			return;
		}
		const FString KeptPath = TestFolder / FString::Printf(TEXT("R_%s"), *Wave->GetName());
		if (!TestFalse(TEXT("Nothing is at the render's asset path yet"), FindPackage(nullptr, *KeptPath) != nullptr || FPackageName::DoesPackageExist(KeptPath)))
		{
			Done.Execute();
			return;
		}
		WhenComplete(Start({ Wave, Empty }, FAudioRenderSettings(), TestFolder), Done, [this, Empty, KeptPath](UAudioRenderResult& Result)
		{
			ExpectParts(Result.Error, {
				FString::Printf(TEXT("RenderSounds: '%s' didn't play"), *DisplayPath(Empty)),
				TEXT("; the waves already rendered were kept: '"),
				FPackageName::GetLongPackageAssetName(KeptPath) });
			if (UObject* Kept = FindObject<USoundWave>(nullptr, *(KeptPath + TEXT(".") + FPackageName::GetLongPackageAssetName(KeptPath))))
			{
				Created.Add(Kept);
			}
			else
			{
				AddError(TEXT("The rendered asset wasn't kept"));
			}
		});
	});

	LatentIt(TEXT("fails the result for a sound that finishes before a parameter event"), [this](const FDoneDelegate& Done)
	{
		USoundWave* Wave = MakeToneWave(0.1f);
		FAudioRenderSettings Settings;
		Settings.ParameterEvents.Add(MakeEvent(1.f, FAudioParameter(TEXT("Anything"), 1.f)));
		ExpectFailure({ Wave }, Settings, FString(), Done, { FString::Printf(TEXT("RenderSounds: '%s' finished after "), *DisplayPath(Wave)), TEXT(", before its parameter event at 1.000 s") });
	});

	LatentIt(TEXT("fails the result when a killswitch it needs is set to 0 during the render"), FTimespan::FromSeconds(60.0), [this](const FDoneDelegate& Done)
	{
		USoundWave* Wave = MakeToneWave(0.25f);
		if (!Wave)
		{
			Done.Execute();
			return;
		}
		Wave->bLooping = true;
		FAudioRenderSettings Settings;
		Settings.DurationSeconds = 2.f;
		const FDoneDelegate OneBlockPerTick = WithOneBlockPerTick(Done);
		UAudioRenderResult* Result = Start({ Wave }, Settings);
		// Set after the call's own checks, as a hotfix would arrive.
		TSharedRef<FScopedCVar<bool>> SwitchedOff = MakeShared<FScopedCVar<bool>>(TEXT("au.AllowDevicesNotUpdatedByManager"), false);
		const FDoneDelegate DoneAndRestore = FDoneDelegate::CreateLambda([SwitchedOff, OneBlockPerTick]()
		{
			OneBlockPerTick.Execute();
		});
		WhenComplete(Result, DoneAndRestore, [this](UAudioRenderResult& Completed)
		{
			ExpectParts(Completed.Error, { TEXT("RenderSounds: au.AllowDevicesNotUpdatedByManager was set to 0 during the render") });
			TestTrue(TEXT("No waves"), Completed.Value.IsEmpty());
		});
	});

	LatentIt(TEXT("completes a canceled call with an error and releases its device"), [this](const FDoneDelegate& Done)
	{
		FAudioDeviceManager* DeviceManager = FAudioDeviceManager::Get();
		USoundWave* Wave = MakeToneWave(0.5f);
		if (!DeviceManager || !Wave)
		{
			TestNotNull(TEXT("Audio device manager"), DeviceManager);
			Done.Execute();
			return;
		}
		Wave->bLooping = true;

		FAudioRenderSettings Settings;
		Settings.DurationSeconds = 600.f;
		const int32 NumDevicesBefore = DeviceManager->GetNumActiveAudioDevices();
		UAudioRenderResult* Result = Start({ Wave }, Settings);
		if (!Result)
		{
			Done.Execute();
			return;
		}

		// Canceled once the render is under way, as the MCP dispatcher does.
		UE::AsyncFunctionResult::FCancellationSource Source = MakeShared<UE::Tasks::FCancellationToken>();
		TSharedRef<int32> NumTicks = MakeShared<int32>(0);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[this, Done, DeviceManager, NumDevicesBefore, StrongResult = TStrongObjectPtr<UAudioRenderResult>(Result), NumTicks, Source](float)
			{
				++(*NumTicks);
				if (*NumTicks == 3)
				{
					TestEqual(TEXT("The render has its own device"), static_cast<int32>(DeviceManager->GetNumActiveAudioDevices()), NumDevicesBefore + 1);
					StrongResult->SetToolCallContext(UE::AsyncFunctionResult::FAsyncFunctionResultContext{ .CancellationToken = Source });
					Source->Cancel();
					return true;
				}
				if (!StrongResult->bIsComplete)
				{
					return true;
				}
				TestEqual(TEXT("Result error"), StrongResult->Error, FString(TEXT("RenderSounds: canceled")));
				TestTrue(TEXT("No waves"), StrongResult->Value.IsEmpty());
				TestEqual(TEXT("The render's device is released"), static_cast<int32>(DeviceManager->GetNumActiveAudioDevices()), NumDevicesBefore);
				Done.Execute();
				return false;
			}));
	});

	Describe(TEXT("raises"), [this]()
	{
		It(TEXT("for None, naming its index"), [this]()
		{
			ExpectRaise({ MakeToneWave(0.1f), nullptr }, FAudioRenderSettings(), { TEXT("RenderSounds: Sounds[1] must not be None") });
		});

		It(TEXT("for a sound in a folder the user cannot see"), [this]()
		{
			const FString HiddenFolder = TestFolder / TEXT("Hidden");
			USoundWave* Hidden = MakeToneWave(0.1f, HiddenFolder);
			if (!Hidden)
			{
				return;
			}
			const FName Owner(TEXT("AudioRenderSoundsSpec"));
			const TSharedRef<FPathPermissionList>& Folders = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().GetFolderPermissionList();
			Folders->AddDenyListItem(Owner, HiddenFolder);
			ON_SCOPE_EXIT
			{
				Folders->UnregisterOwner(Owner);
			};
			ExpectRaise({ Hidden }, FAudioRenderSettings(), { FString::Printf(TEXT("RenderSounds: '%s' is not accessible"), *DisplayPath(Hidden)) });
		});

		It(TEXT("for a looping sound with no DurationSeconds"), [this]()
		{
			USoundWave* Loop = MakeSilentLoop();
			ExpectRaise({ Loop }, FAudioRenderSettings(), { FString::Printf(TEXT("RenderSounds: '%s' loops, so DurationSeconds must be more than 0"), *DisplayPath(Loop)) });
		});

		It(TEXT("for a sound that would render longer than MaxRenderSeconds"), [this]()
		{
			USoundWave* Wave = MakeToneWave(0.5f);
			FAudioRenderSettings Settings;
			Settings.TailSeconds = 599.75f;
			ExpectRaise({ Wave }, Settings, { FString::Printf(TEXT("RenderSounds: '%s' plays for 0.5 s, so with TailSeconds it would render more than 600 s"), *DisplayPath(Wave)) });
		});

		for (const TPair<const TCHAR*, float>& Duration : TArray<TPair<const TCHAR*, float>>{
			{ TEXT("NaN"), std::numeric_limits<float>::quiet_NaN() },
			{ TEXT("negative"), -1.f },
			{ TEXT("over MaxRenderSeconds"), 601.f } })
		{
			It(FString::Printf(TEXT("for a DurationSeconds that's %s"), Duration.Key), [this, Value = Duration.Value]()
			{
				FAudioRenderSettings Settings;
				Settings.DurationSeconds = Value;
				ExpectRaise({ MakeToneWave(0.1f) }, Settings, { TEXT("RenderSounds: DurationSeconds must be finite, at least 0 and at most 600, not ") });
			});
		}

		It(TEXT("for a negative TailSeconds"), [this]()
		{
			FAudioRenderSettings Settings;
			Settings.TailSeconds = -0.5f;
			ExpectRaise({ MakeToneWave(0.1f) }, Settings, { TEXT("RenderSounds: TailSeconds must be finite, at least 0 and at most 600, not -0.5") });
		});

		It(TEXT("for DurationSeconds plus TailSeconds over MaxRenderSeconds"), [this]()
		{
			FAudioRenderSettings Settings;
			Settings.DurationSeconds = 400.f;
			Settings.TailSeconds = 300.f;
			ExpectRaise({ MakeToneWave(0.1f) }, Settings, { TEXT("RenderSounds: DurationSeconds plus TailSeconds must be at most 600, not 700") });
		});

		It(TEXT("for a spatialized render with an unnormalized SourceTransform rotation"), [this]()
		{
			FAudioRenderSettings Settings;
			Settings.bSpatialize = true;
			Settings.SourceTransform.SetRotation(FQuat(2.0, 0.0, 0.0, 0.0));
			ExpectRaise({ MakeToneWave(0.1f) }, Settings, { TEXT("RenderSounds: SourceTransform must be finite, with a normalized rotation") });
		});

		It(TEXT("for parameter events at a negative time or past DurationSeconds"), [this]()
		{
			FAudioRenderSettings Settings;
			Settings.DurationSeconds = 1.f;
			Settings.ParameterEvents.Add(MakeEvent(-0.5f, FAudioParameter(TEXT("A"), 1.f)));
			Settings.ParameterEvents.Add(MakeEvent(1.f, FAudioParameter(TEXT("B"), 1.f)));
			ExpectRaise({ MakeToneWave(0.1f) }, Settings, {
				TEXT("RenderSounds: ParameterEvents[0].TimeSeconds must be finite and at least 0, not -0.5"),
				TEXT("ParameterEvents[1].TimeSeconds must be less than DurationSeconds (1), not 1") });
		});

		It(TEXT("for a parameter event at MaxRenderSeconds or later"), [this]()
		{
			FAudioRenderSettings Settings;
			Settings.ParameterEvents.Add(MakeEvent(FAudioRenderSettings::MaxRenderSeconds, FAudioParameter(TEXT("A"), 1.f)));
			ExpectRaise({ MakeToneWave(0.1f) }, Settings, {
				FString::Printf(TEXT("RenderSounds: ParameterEvents[0].TimeSeconds must be less than MaxRenderSeconds (%g), not %g"), FAudioRenderSettings::MaxRenderSeconds, FAudioRenderSettings::MaxRenderSeconds) });
		});

		It(TEXT("for a parameter the sound doesn't take"), [this]()
		{
			USoundWave* Wave = MakeToneWave(0.1f);
			FAudioRenderSettings Settings;
			FAudioParameter Untyped;
			Untyped.ParamName = TEXT("Untyped");
			Settings.Parameters.Add(Untyped);
			ExpectRaise({ Wave }, Settings, { FString::Printf(TEXT("RenderSounds: Parameters[0] ('Untyped') isn't a valid parameter for '%s': it needs a name and a type"), *DisplayPath(Wave)) });
		});

		It(TEXT("for an invalid DestinationFolder"), [this]()
		{
			ExpectRaise({ MakeToneWave(0.1f) }, FAudioRenderSettings(), { TEXT("RenderSounds: DestinationFolder 'NotAPath' is not a valid folder: ") }, TEXT("NotAPath"));
		});

		It(TEXT("for a DestinationFolder the user can't create assets in"), [this]()
		{
			const FString Denied = TestFolder / TEXT("Denied");
			const FName Owner(TEXT("AudioRenderSoundsSpec"));
			const TSharedRef<FPathPermissionList>& Writable = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().GetWritableFolderPermissionList();
			Writable->AddDenyListItem(Owner, Denied);
			ON_SCOPE_EXIT
			{
				Writable->UnregisterOwner(Owner);
			};
			ExpectRaise({ MakeToneWave(0.1f) }, FAudioRenderSettings(), { FString::Printf(TEXT("RenderSounds: cannot create assets in '%s'"), *UE::Audio::EditorScripting::ToDisplayPath(Denied)) }, Denied);
		});

		It(TEXT("for a read-only sound with a DestinationFolder"), [this]()
		{
			const FString ReadOnlyFolder = TestFolder / TEXT("ReadOnly");
			USoundWave* ReadOnly = MakeToneWave(0.1f, ReadOnlyFolder);
			if (!ReadOnly)
			{
				return;
			}
			const FName Owner(TEXT("AudioRenderSoundsSpec"));
			const TSharedRef<FPathPermissionList>& Writable = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().GetWritableFolderPermissionList();
			Writable->AddDenyListItem(Owner, ReadOnlyFolder);
			ON_SCOPE_EXIT
			{
				Writable->UnregisterOwner(Owner);
			};
			ExpectRaise({ ReadOnly }, FAudioRenderSettings(), { FString::Printf(TEXT("RenderSounds: '%s' is read-only, so it can be rendered only without a DestinationFolder"), *DisplayPath(ReadOnly)) }, TestFolder);
		});

		It(TEXT("while a device behaviour the render needs is switched off"), [this]()
		{
			const FScopedCVar<bool> AllowRenderOnRequestOnly(TEXT("au.nrt.AllowRenderOnRequestOnly"), false);
			ExpectRaise({ MakeToneWave(0.1f) }, FAudioRenderSettings(), { TEXT("RenderSounds: offline renders need au.nrt.AllowRenderOnRequestOnly=1") });
		});

		It(TEXT("once, naming every problem, before doing any work"), [this]()
		{
			USoundWave* Loop = MakeSilentLoop();
			FAudioRenderSettings Settings;
			Settings.ParameterEvents.Add(MakeEvent(-1.f, FAudioParameter(TEXT("A"), 1.f)));
			ExpectRaise({ nullptr, Loop }, Settings, {
				TEXT("RenderSounds: ParameterEvents[0].TimeSeconds must be finite and at least 0, not -1"),
				TEXT("; Sounds[0] must not be None; "),
				FString::Printf(TEXT("'%s' loops"), *DisplayPath(Loop)) });
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
