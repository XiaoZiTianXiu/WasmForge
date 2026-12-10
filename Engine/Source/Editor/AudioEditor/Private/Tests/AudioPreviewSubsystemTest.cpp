// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetToolsModule.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "AudioParameter.h"
#include "AudioPreviewSubsystem.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "Components/AudioComponent.h"
#include "Containers/Ticker.h"
#include "Editor.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "ObjectTools.h"
#include "Sound/SoundCue.h"
#include "Sound/SoundNodeWavePlayer.h"
#include "Sound/SoundWave.h"
#include "SoundCueEditorSubsystem.h"
#include "UObject/StrongObjectPtr.h"

BEGIN_DEFINE_SPEC(
	FAudioPreviewSubsystemSpec,
	TEXT("Audio.Editor.AudioPreviewSubsystem"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	const TCHAR* TestFolder = TEXT("/Game/AudioPreviewSubsystemSpec");
	const FName PermissionOwner = TEXT("AudioPreviewSubsystemSpec");

	UAudioPreviewSubsystem* Subsystem = nullptr;
	TArray<TWeakObjectPtr<USoundCue>> Created;

	static IAssetTools& GetAssetTools()
	{
		return FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	}

	static USoundWave* LoadSineWave()
	{
		return LoadObject<USoundWave>(nullptr, TEXT("/Engine/EngineSounds/1kSineTonePing.1kSineTonePing"));
	}

	// MetaSounds are the only sounds that declare parameters; loaded by path because AudioEditor does not depend on the MetaSound plugin.
	static USoundBase* LoadMetaSound()
	{
		return LoadObject<USoundBase>(nullptr, TEXT("/Metasound/DefaultAssets/Sources/MSS_PlayRandom_Oneshot.MSS_PlayRandom_Oneshot"));
	}

	USoundCue* NewSoundCue(bool bLooping = false)
	{
		USoundCueEditorSubsystem* SoundCues = GEditor->GetEditorSubsystem<USoundCueEditorSubsystem>();
		USoundCue* SoundCue = SoundCues->CreateSoundCue(TestFolder, FString::Printf(TEXT("SC_Spec_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short)));
		if (!TestNotNull(TEXT("Created Sound Cue"), SoundCue))
		{
			return nullptr;
		}
		Created.Add(SoundCue);

		USoundNodeWavePlayer* Player = Cast<USoundNodeWavePlayer>(SoundCues->AddNode(SoundCue, USoundNodeWavePlayer::StaticClass()));
		Player->SetSoundWave(LoadSineWave());
		Player->bLooping = bLooping;
		SoundCues->SetRootNode(SoundCue, Player);
		return SoundCue;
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
	static FString CaptureErrors(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}

	void ExpectRaise(const FString& Expected, TFunction<void()>&& Call)
	{
		AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		const FString Raised = CaptureErrors(MoveTemp(Call));
		TestTrue(FString::Printf(TEXT("Raised the expected script error (got '%s')"), *Raised), Raised.Contains(Expected));
	}

	void ExpectNoRaise(const TCHAR* What, TFunction<void()>&& Call)
	{
		TestEqual(FString::Printf(TEXT("%s raises nothing"), What), CaptureErrors(MoveTemp(Call)), FString());
	}

	static void WhenComplete(UAsyncFunctionResultVoid* Result, TFunction<void()>&& Check)
	{
		FTSTicker::GetCoreTicker().AddTicker(TEXT("AudioPreviewSubsystemSpec"), 0.0f,
			[StrongResult = TStrongObjectPtr<UAsyncFunctionResultVoid>(Result), Check = MoveTemp(Check)](float) -> bool
			{
				if (!StrongResult->bIsComplete)
				{
					return true;
				}
				Check();
				return false;
			});
	}

END_DEFINE_SPEC(FAudioPreviewSubsystemSpec)

void FAudioPreviewSubsystemSpec::Define()
{
	BeforeEach([this]()
	{
		Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAudioPreviewSubsystem>() : nullptr;
		TestNotNull(TEXT("Subsystem"), Subsystem);
	});

	AfterEach([this]()
	{
		Subsystem->StopPreview();
		GetAssetTools().GetFolderPermissionList()->UnregisterOwner(PermissionOwner);

		TArray<UObject*> ToDelete;
		for (const TWeakObjectPtr<USoundCue>& SoundCue : Created)
		{
			if (SoundCue.IsValid())
			{
				ToDelete.Add(SoundCue.Get());
			}
		}
		ObjectTools::DeleteObjectsUnchecked(ToDelete);
		Created.Reset();
	});

	Describe(TEXT("PreviewSound"), [this]()
	{
		It(TEXT("plays a sound on the editor preview voice"), [this]()
		{
			if (!HasAudio())
			{
				return;
			}
			USoundWave* SineWave = LoadSineWave();
			ExpectNoRaise(TEXT("PreviewSound"), [this, SineWave]() { Subsystem->PreviewSound(SineWave); });
			TestTrue(TEXT("IsPreviewing"), Subsystem->IsPreviewing());
			TestEqual(TEXT("Preview voice plays the sound"), GEditor->GetPreviewAudioComponent()->Sound.Get(), static_cast<USoundBase*>(SineWave));
		});

		It(TEXT("plays from a start time inside the sound"), [this]()
		{
			if (!HasAudio())
			{
				return;
			}
			USoundWave* SineWave = LoadSineWave();
			ExpectNoRaise(TEXT("PreviewSound"), [this, SineWave]() { Subsystem->PreviewSound(SineWave, SineWave->GetDuration() * 0.5f); });
			TestTrue(TEXT("IsPreviewing"), Subsystem->IsPreviewing());
		});

		It(TEXT("rejects a null sound"), [this]()
		{
			ExpectRaise(TEXT("PreviewSound: Sound must not be null"), [this]() { Subsystem->PreviewSound(nullptr); });
		});

		It(TEXT("rejects a negative or non-finite start time"), [this]()
		{
			USoundWave* SineWave = LoadSineWave();
			ExpectRaise(TEXT("PreviewSound: StartTime must be zero or more, got -1"), [this, SineWave]() { Subsystem->PreviewSound(SineWave, -1.0f); });
			ExpectRaise(TEXT("PreviewSound: StartTime must be zero or more"), [this, SineWave]() { Subsystem->PreviewSound(SineWave, std::numeric_limits<float>::quiet_NaN()); });
			TestFalse(TEXT("IsPreviewing"), Subsystem->IsPreviewing());
		});

		It(TEXT("rejects a start time past the end of the sound"), [this]()
		{
			USoundWave* SineWave = LoadSineWave();
			ExpectRaise(TEXT("is past the end of"), [this, SineWave]() { Subsystem->PreviewSound(SineWave, SineWave->GetDuration() + 1.0f); });
			TestFalse(TEXT("IsPreviewing"), Subsystem->IsPreviewing());
		});

		It(TEXT("accepts any start time for a looping sound"), [this]()
		{
			if (!HasAudio())
			{
				return;
			}
			USoundCue* SoundCue = NewSoundCue(true /* bLooping */);
			ExpectNoRaise(TEXT("PreviewSound"), [this, SoundCue]() { Subsystem->PreviewSound(SoundCue, 10.0f); });
		});

		It(TEXT("raises when editor audio is unavailable"), [this]()
		{
			if (Subsystem->IsPreviewAvailable())
			{
				AddInfo(TEXT("Skipped: editor audio is available"));
				return;
			}
			ExpectRaise(TEXT("PreviewSound: editor audio is unavailable"), [this]() { Subsystem->PreviewSound(LoadSineWave()); });
		});
	});

	Describe(TEXT("PreviewSoundCueNode"), [this]()
	{
		It(TEXT("plays one node and its subtree, not the whole cue"), [this]()
		{
			if (!HasAudio())
			{
				return;
			}
			USoundCue* SoundCue = NewSoundCue();
			USoundNode* Player = SoundCue->FirstNode;
			ExpectNoRaise(TEXT("PreviewSoundCueNode"), [this, SoundCue, Player]() { Subsystem->PreviewSoundCueNode(SoundCue, Player); });
			TestTrue(TEXT("IsPreviewing"), Subsystem->IsPreviewing());

			const USoundCue* PreviewCue = Cast<USoundCue>(GEditor->GetPreviewAudioComponent()->Sound);
			TestTrue(TEXT("Preview voice plays a cue rooted at the node"), PreviewCue && PreviewCue != SoundCue && PreviewCue->FirstNode == Player);
		});

		It(TEXT("plays an unconnected node"), [this]()
		{
			if (!HasAudio())
			{
				return;
			}
			USoundCue* SoundCue = NewSoundCue();
			USoundCueEditorSubsystem* SoundCues = GEditor->GetEditorSubsystem<USoundCueEditorSubsystem>();
			USoundNodeWavePlayer* Unconnected = Cast<USoundNodeWavePlayer>(SoundCues->AddNode(SoundCue, USoundNodeWavePlayer::StaticClass()));
			Unconnected->SetSoundWave(LoadSineWave());
			ExpectNoRaise(TEXT("PreviewSoundCueNode"), [this, SoundCue, Unconnected]() { Subsystem->PreviewSoundCueNode(SoundCue, Unconnected); });
			TestTrue(TEXT("IsPreviewing"), Subsystem->IsPreviewing());
		});

		It(TEXT("rejects null arguments, a node from another cue and a negative start time"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			USoundCue* OtherCue = NewSoundCue();
			if (!SoundCue || !OtherCue)
			{
				return;
			}
			ExpectRaise(TEXT("PreviewSoundCueNode: SoundCue and Node must not be null"), [this, SoundCue]() { Subsystem->PreviewSoundCueNode(SoundCue, nullptr); });
			ExpectRaise(TEXT("PreviewSoundCueNode: SoundCue and Node must not be null"), [this, SoundCue]() { Subsystem->PreviewSoundCueNode(nullptr, SoundCue->FirstNode); });
			ExpectRaise(TEXT("is not a node in"), [this, SoundCue, OtherCue]() { Subsystem->PreviewSoundCueNode(SoundCue, OtherCue->FirstNode); });
			ExpectRaise(TEXT("PreviewSoundCueNode: StartTime must be zero or more"), [this, SoundCue]() { Subsystem->PreviewSoundCueNode(SoundCue, SoundCue->FirstNode, -0.5f); });
			TestFalse(TEXT("IsPreviewing"), Subsystem->IsPreviewing());
		});
	});

	Describe(TEXT("StopPreview"), [this]()
	{
		It(TEXT("stops the current preview"), [this]()
		{
			if (!HasAudio())
			{
				return;
			}
			Subsystem->PreviewSound(LoadSineWave());
			ExpectNoRaise(TEXT("StopPreview"), [this]() { Subsystem->StopPreview(); });
			TestFalse(TEXT("IsPreviewing"), Subsystem->IsPreviewing());
		});

		It(TEXT("releases a previewed node, so its Sound Cue can be deleted"), [this]()
		{
			if (!HasAudio())
			{
				return;
			}
			USoundCue* SoundCue = NewSoundCue();
			Subsystem->PreviewSoundCueNode(SoundCue, SoundCue->FirstNode);
			USoundCue* PreviewCue = Cast<USoundCue>(GEditor->GetPreviewAudioComponent()->Sound);
			if (!TestNotNull(TEXT("Preview cue"), PreviewCue))
			{
				return;
			}
			Subsystem->StopPreview();
			TestNull(TEXT("Preview cue still references the node"), PreviewCue->FirstNode.Get());
		});

		It(TEXT("does nothing when nothing is previewing"), [this]()
		{
			ExpectNoRaise(TEXT("StopPreview"), [this]() { Subsystem->StopPreview(); });
			TestFalse(TEXT("IsPreviewing"), Subsystem->IsPreviewing());
		});
	});

	Describe(TEXT("WaitForPreviewToFinishAsync"), [this]()
	{
		It(TEXT("fails a timeout that is not positive"), [this]()
		{
			for (const double Timeout : { 0.0, -1.0, std::numeric_limits<double>::infinity() })
			{
				const UAsyncFunctionResultVoid* Result = Subsystem->WaitForPreviewToFinishAsync(Timeout);
				TestTrue(TEXT("Complete"), Result->bIsComplete);
				TestTrue(FString::Printf(TEXT("Error '%s'"), *Result->Error), Result->Error.Contains(TEXT("WaitForPreviewToFinishAsync: TimeoutSeconds must be positive")));
			}
		});

		It(TEXT("completes at once when nothing is previewing"), [this]()
		{
			const UAsyncFunctionResultVoid* Result = Subsystem->WaitForPreviewToFinishAsync(1.0);
			TestTrue(TEXT("Complete"), Result->bIsComplete);
			TestEqual(TEXT("Error"), Result->Error, FString());
		});

		LatentIt(TEXT("completes when the preview finishes"), FTimespan::FromSeconds(10.0), [this](const FDoneDelegate& Done)
		{
			if (!HasAudio())
			{
				Done.Execute();
				return;
			}
			Subsystem->PreviewSound(LoadSineWave());
			UAsyncFunctionResultVoid* Result = Subsystem->WaitForPreviewToFinishAsync(5.0);
			TestFalse(TEXT("Complete while playing"), Result->bIsComplete);
			WhenComplete(Result, [this, Result, Done]()
			{
				TestEqual(TEXT("Error"), Result->Error, FString());
				TestFalse(TEXT("IsPreviewing"), Subsystem->IsPreviewing());
				Done.Execute();
			});
		});

		LatentIt(TEXT("completes when the preview is stopped or replaced"), FTimespan::FromSeconds(10.0), [this](const FDoneDelegate& Done)
		{
			if (!HasAudio())
			{
				Done.Execute();
				return;
			}
			USoundCue* SoundCue = NewSoundCue(true /* bLooping */);
			Subsystem->PreviewSound(SoundCue);
			UAsyncFunctionResultVoid* Stopped = Subsystem->WaitForPreviewToFinishAsync(5.0);
			Subsystem->StopPreview();
			WhenComplete(Stopped, [this, SoundCue, Stopped, Done]()
			{
				TestEqual(TEXT("Error after stop"), Stopped->Error, FString());

				Subsystem->PreviewSound(SoundCue);
				UAsyncFunctionResultVoid* Replaced = Subsystem->WaitForPreviewToFinishAsync(5.0);
				Subsystem->PreviewSound(SoundCue);
				TestTrue(TEXT("New preview playing"), Subsystem->IsPreviewing());
				WhenComplete(Replaced, [this, Replaced, Done]()
				{
					TestEqual(TEXT("Error after replace"), Replaced->Error, FString());
					Done.Execute();
				});
			});
		});

		LatentIt(TEXT("fails when the timeout elapses first"), FTimespan::FromSeconds(10.0), [this](const FDoneDelegate& Done)
		{
			if (!HasAudio())
			{
				Done.Execute();
				return;
			}
			Subsystem->PreviewSound(NewSoundCue(true /* bLooping */));
			UAsyncFunctionResultVoid* Result = Subsystem->WaitForPreviewToFinishAsync(0.25);
			WhenComplete(Result, [this, Result, Done]()
			{
				TestTrue(FString::Printf(TEXT("Error '%s'"), *Result->Error), Result->Error.Contains(TEXT("still playing when the timeout elapsed")));
				TestTrue(TEXT("Preview keeps playing"), Subsystem->IsPreviewing());
				Done.Execute();
			});
		});
	});

	Describe(TEXT("Parameters"), [this]()
	{
		It(TEXT("reject an empty name"), [this]()
		{
			ExpectRaise(TEXT("SetPreviewFloatParameter: ParameterName must not be empty"), [this]() { Subsystem->SetPreviewFloatParameter(NAME_None, 1.0f); });
		});

		It(TEXT("reject every setter when nothing is previewing"), [this]()
		{
			const FName Name = TEXT("Anything");
			ExpectRaise(TEXT("SetPreviewFloatParameter: nothing is previewing"), [this, Name]() { Subsystem->SetPreviewFloatParameter(Name, 1.0f); });
			ExpectRaise(TEXT("SetPreviewIntParameter: nothing is previewing"), [this, Name]() { Subsystem->SetPreviewIntParameter(Name, 1); });
			ExpectRaise(TEXT("SetPreviewBoolParameter: nothing is previewing"), [this, Name]() { Subsystem->SetPreviewBoolParameter(Name, true); });
			ExpectRaise(TEXT("SetPreviewTriggerParameter: nothing is previewing"), [this, Name]() { Subsystem->SetPreviewTriggerParameter(Name); });
		});

		It(TEXT("reject a sound that does not accept parameters"), [this]()
		{
			if (!HasAudio())
			{
				return;
			}
			Subsystem->PreviewSound(LoadSineWave());
			ExpectRaise(TEXT("does not accept parameters"), [this]() { Subsystem->SetPreviewFloatParameter(TEXT("Anything"), 1.0f); });
		});

		It(TEXT("pass any name to a Sound Cue, whose nodes read parameters without declaring them"), [this]()
		{
			if (!HasAudio())
			{
				return;
			}
			Subsystem->PreviewSound(NewSoundCue(true /* bLooping */));
			ExpectNoRaise(TEXT("SetPreviewFloatParameter"), [this]() { Subsystem->SetPreviewFloatParameter(TEXT("Anything"), 1.0f); });
			ExpectNoRaise(TEXT("SetPreviewIntParameter"), [this]() { Subsystem->SetPreviewIntParameter(TEXT("Anything"), 1); });
			ExpectNoRaise(TEXT("SetPreviewBoolParameter"), [this]() { Subsystem->SetPreviewBoolParameter(TEXT("Anything"), true); });
			ExpectNoRaise(TEXT("SetPreviewTriggerParameter"), [this]() { Subsystem->SetPreviewTriggerParameter(TEXT("Anything")); });
		});

		It(TEXT("check names against a MetaSound's declared inputs"), [this]()
		{
			if (!HasAudio())
			{
				return;
			}
			USoundBase* MetaSound = LoadMetaSound();
			if (!MetaSound)
			{
				AddInfo(TEXT("Skipped: the MetaSound plugin's default assets are not available"));
				return;
			}
			Subsystem->PreviewSound(MetaSound);

			TArray<FAudioParameter> Declared;
			MetaSound->GetAllDefaultParameters(Declared);
			const FAudioParameter* Input = Declared.FindByPredicate([](const FAudioParameter& Parameter)
			{
				return Parameter.ParamType == EAudioParameterType::Float || Parameter.ParamType == EAudioParameterType::Integer
					|| Parameter.ParamType == EAudioParameterType::Boolean || Parameter.ParamType == EAudioParameterType::Trigger;
			});
			if (Input)
			{
				const FName InputName = Input->ParamName;
				const EAudioParameterType InputType = Input->ParamType;
				ExpectNoRaise(TEXT("Setting a declared input"), [this, InputName, InputType]()
				{
					switch (InputType)
					{
					case EAudioParameterType::Float:
						Subsystem->SetPreviewFloatParameter(InputName, 0.5f);
						break;
					case EAudioParameterType::Integer:
						Subsystem->SetPreviewIntParameter(InputName, 1);
						break;
					case EAudioParameterType::Boolean:
						Subsystem->SetPreviewBoolParameter(InputName, true);
						break;
					default:
						Subsystem->SetPreviewTriggerParameter(InputName);
						break;
					}
				});
			}
			ExpectRaise(TEXT("has no float parameter named 'NotAnInput'"), [this]() { Subsystem->SetPreviewFloatParameter(TEXT("NotAnInput"), 1.0f); });
			ExpectRaise(TEXT("has no trigger parameter named 'NotAnInput'"), [this]() { Subsystem->SetPreviewTriggerParameter(TEXT("NotAnInput")); });
		});
	});

	Describe(TEXT("Volume, pitch and pause"), [this]()
	{
		It(TEXT("set the playing preview's volume and pitch"), [this]()
		{
			if (!HasAudio())
			{
				return;
			}
			Subsystem->PreviewSound(NewSoundCue(true /* bLooping */));
			ExpectNoRaise(TEXT("SetPreviewVolumeMultiplier"), [this]() { Subsystem->SetPreviewVolumeMultiplier(0.5f); });
			ExpectNoRaise(TEXT("SetPreviewPitchMultiplier"), [this]() { Subsystem->SetPreviewPitchMultiplier(1.5f); });
			TestEqual(TEXT("Volume"), GEditor->GetPreviewAudioComponent()->VolumeMultiplier, 0.5f);
			TestEqual(TEXT("Pitch"), GEditor->GetPreviewAudioComponent()->PitchMultiplier, 1.5f);
		});

		It(TEXT("start the next preview unpaused, at the sound's own volume and pitch"), [this]()
		{
			if (!HasAudio())
			{
				return;
			}
			USoundCue* SoundCue = NewSoundCue(true /* bLooping */);
			Subsystem->PreviewSound(SoundCue);
			Subsystem->SetPreviewVolumeMultiplier(0.5f);
			Subsystem->SetPreviewPitchMultiplier(1.5f);
			Subsystem->SetPreviewPaused(true);
			Subsystem->PreviewSound(SoundCue);
			TestEqual(TEXT("Volume"), GEditor->GetPreviewAudioComponent()->VolumeMultiplier, 1.0f);
			TestEqual(TEXT("Pitch"), GEditor->GetPreviewAudioComponent()->PitchMultiplier, 1.0f);
			TestFalse(TEXT("IsPreviewPaused"), Subsystem->IsPreviewPaused());
		});

		It(TEXT("reject a negative or non-finite volume and a pitch that is not positive"), [this]()
		{
			if (!HasAudio())
			{
				return;
			}
			Subsystem->PreviewSound(NewSoundCue(true /* bLooping */));
			ExpectRaise(TEXT("SetPreviewVolumeMultiplier: VolumeMultiplier must be zero or more, got -1"), [this]() { Subsystem->SetPreviewVolumeMultiplier(-1.0f); });
			ExpectRaise(TEXT("SetPreviewVolumeMultiplier: VolumeMultiplier must be zero or more"), [this]() { Subsystem->SetPreviewVolumeMultiplier(std::numeric_limits<float>::infinity()); });
			ExpectRaise(TEXT("SetPreviewPitchMultiplier: PitchMultiplier must be positive, got 0"), [this]() { Subsystem->SetPreviewPitchMultiplier(0.0f); });
			ExpectRaise(TEXT("SetPreviewPitchMultiplier: PitchMultiplier must be positive"), [this]() { Subsystem->SetPreviewPitchMultiplier(std::numeric_limits<float>::quiet_NaN()); });
			TestEqual(TEXT("Volume"), GEditor->GetPreviewAudioComponent()->VolumeMultiplier, 1.0f);
			TestEqual(TEXT("Pitch"), GEditor->GetPreviewAudioComponent()->PitchMultiplier, 1.0f);
		});

		It(TEXT("pause and resume the preview, which still counts as previewing while paused"), [this]()
		{
			if (!HasAudio())
			{
				return;
			}
			Subsystem->PreviewSound(NewSoundCue(true /* bLooping */));
			TestFalse(TEXT("IsPreviewPaused before pausing"), Subsystem->IsPreviewPaused());
			ExpectNoRaise(TEXT("SetPreviewPaused(true)"), [this]() { Subsystem->SetPreviewPaused(true); });
			TestTrue(TEXT("IsPreviewPaused"), Subsystem->IsPreviewPaused());
			TestTrue(TEXT("IsPreviewing while paused"), Subsystem->IsPreviewing());
			ExpectNoRaise(TEXT("SetPreviewPaused(false)"), [this]() { Subsystem->SetPreviewPaused(false); });
			TestFalse(TEXT("IsPreviewPaused after resuming"), Subsystem->IsPreviewPaused());
			TestTrue(TEXT("IsPreviewing after resuming"), Subsystem->IsPreviewing());
		});

		It(TEXT("reject every control when nothing is previewing"), [this]()
		{
			ExpectRaise(TEXT("SetPreviewVolumeMultiplier: nothing is previewing"), [this]() { Subsystem->SetPreviewVolumeMultiplier(0.5f); });
			ExpectRaise(TEXT("SetPreviewPitchMultiplier: nothing is previewing"), [this]() { Subsystem->SetPreviewPitchMultiplier(1.5f); });
			ExpectRaise(TEXT("SetPreviewPaused: nothing is previewing"), [this]() { Subsystem->SetPreviewPaused(true); });
			TestFalse(TEXT("IsPreviewPaused"), Subsystem->IsPreviewPaused());
		});
	});

	Describe(TEXT("Read-back"), [this]()
	{
		It(TEXT("reports nothing when nothing is previewing"), [this]()
		{
			Subsystem->StopPreview();
			TestNull(TEXT("GetPreviewSound"), Subsystem->GetPreviewSound());
			TestNull(TEXT("GetPreviewSoundCueNode"), Subsystem->GetPreviewSoundCueNode());
		});

		It(TEXT("reports a previewed sound"), [this]()
		{
			if (!HasAudio())
			{
				return;
			}
			USoundWave* SineWave = LoadSineWave();
			Subsystem->PreviewSound(SineWave);
			TestEqual(TEXT("GetPreviewSound"), Subsystem->GetPreviewSound(), static_cast<USoundBase*>(SineWave));
			TestNull(TEXT("GetPreviewSoundCueNode"), Subsystem->GetPreviewSoundCueNode());
		});

		It(TEXT("reports a previewed Sound Cue node and its Sound Cue"), [this]()
		{
			if (!HasAudio())
			{
				return;
			}
			USoundCue* SoundCue = NewSoundCue(true /* bLooping */);
			if (!SoundCue)
			{
				return;
			}
			USoundNode* Player = SoundCue->FirstNode;
			Subsystem->PreviewSoundCueNode(SoundCue, Player);
			TestEqual(TEXT("GetPreviewSound"), Subsystem->GetPreviewSound(), static_cast<USoundBase*>(SoundCue));
			TestEqual(TEXT("GetPreviewSoundCueNode"), Subsystem->GetPreviewSoundCueNode(), Player);
		});

		It(TEXT("reports a whole Sound Cue without a node"), [this]()
		{
			if (!HasAudio())
			{
				return;
			}
			USoundCue* SoundCue = NewSoundCue(true /* bLooping */);
			if (!SoundCue)
			{
				return;
			}
			Subsystem->PreviewSound(SoundCue);
			TestEqual(TEXT("GetPreviewSound"), Subsystem->GetPreviewSound(), static_cast<USoundBase*>(SoundCue));
			TestNull(TEXT("GetPreviewSoundCueNode"), Subsystem->GetPreviewSoundCueNode());
		});

		It(TEXT("reports a sound the Content Browser started previewing"), [this]()
		{
			if (!HasAudio())
			{
				return;
			}
			USoundWave* SineWave = LoadSineWave();
			GEditor->PlayPreviewSound(SineWave);
			TestEqual(TEXT("GetPreviewSound"), Subsystem->GetPreviewSound(), static_cast<USoundBase*>(SineWave));
		});

		It(TEXT("reports nothing once the preview stops"), [this]()
		{
			if (!HasAudio())
			{
				return;
			}
			USoundCue* SoundCue = NewSoundCue(true /* bLooping */);
			if (!SoundCue)
			{
				return;
			}
			Subsystem->PreviewSoundCueNode(SoundCue, SoundCue->FirstNode);
			Subsystem->StopPreview();
			TestNull(TEXT("GetPreviewSound"), Subsystem->GetPreviewSound());
			TestNull(TEXT("GetPreviewSoundCueNode"), Subsystem->GetPreviewSoundCueNode());
		});
	});

	Describe(TEXT("Asset permissions"), [this]()
	{
		It(TEXT("reject previewing a sound in a hidden folder"), [this]()
		{
			USoundCue* SoundCue = NewSoundCue();
			if (!SoundCue)
			{
				return;
			}
			GetAssetTools().GetFolderPermissionList()->AddDenyListItem(PermissionOwner, TestFolder);

			AddExpectedMessagePlain(TEXT("is not accessible"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
			TestTrue(TEXT("PreviewSound raises"), CaptureErrors([this, SoundCue]() { Subsystem->PreviewSound(SoundCue); }).Contains(TEXT("PreviewSound: ")));
			TestTrue(TEXT("PreviewSoundCueNode raises"), CaptureErrors([this, SoundCue]() { Subsystem->PreviewSoundCueNode(SoundCue, SoundCue->FirstNode); }).Contains(TEXT("PreviewSoundCueNode: ")));
			TestFalse(TEXT("IsPreviewing"), Subsystem->IsPreviewing());
		});

		It(TEXT("report nothing for a sound in a hidden folder, without naming it"), [this]()
		{
			if (!HasAudio())
			{
				return;
			}
			USoundCue* SoundCue = NewSoundCue(true /* bLooping */);
			if (!SoundCue)
			{
				return;
			}
			Subsystem->PreviewSoundCueNode(SoundCue, SoundCue->FirstNode);
			GetAssetTools().GetFolderPermissionList()->AddDenyListItem(PermissionOwner, TestFolder);

			USoundBase* Sound = nullptr;
			USoundNode* Node = nullptr;
			TestTrue(TEXT("GetPreviewSound is silent"), CaptureErrors([this, &Sound]() { Sound = Subsystem->GetPreviewSound(); }).IsEmpty());
			TestTrue(TEXT("GetPreviewSoundCueNode is silent"), CaptureErrors([this, &Node]() { Node = Subsystem->GetPreviewSoundCueNode(); }).IsEmpty());
			TestNull(TEXT("GetPreviewSound"), Sound);
			TestNull(TEXT("GetPreviewSoundCueNode"), Node);
		});
	});
}

#endif
