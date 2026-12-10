// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ActorFactories/ActorFactory.h"
#include "AssetToolsModule.h"
#include "Audio/AudioDebug.h"
#include "AudioDevice.h"
#include "AudioDeviceManager.h"
#include "AudioMixerBlueprintLibrary.h"
#include "AudioRuntimeStateSubsystem.h"
#include "AudioThread.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "Builders/CubeBuilder.h"
#include "Components/AudioComponent.h"
#include "Containers/Ticker.h"
#include "CoreGlobals.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Engine/World.h"
#include "Factories/AudioBusFactory.h"
#include "Factories/ReverbEffectFactory.h"
#include "Factories/SoundClassFactory.h"
#include "Factories/SoundCueFactoryNew.h"
#include "Factories/SoundMixFactory.h"
#include "Factories/SoundSubmixEffectFactory.h"
#include "Factories/SoundSubmixFactory.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Math/NumericLimits.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/ScopeExit.h"
#include "ObjectTools.h"
#include "Sound/AudioBus.h"
#include "Sound/AudioVolume.h"
#include "Sound/ReverbEffect.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundCue.h"
#include "Sound/SoundMix.h"
#include "Sound/SoundSourceBus.h"
#include "Sound/SoundSubmix.h"
#include "Sound/SoundWave.h"
#include "Sound/SoundWaveProcedural.h"
#include "SubmixEffects/AudioMixerSubmixEffectReverb.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#include <limits>

BEGIN_DEFINE_SPEC(
	FAudioRuntimeStateSubsystemSpec,
	TEXT("Audio.Editor.AudioRuntimeStateSubsystem"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	static constexpr const TCHAR* AssetFolder = TEXT("/Game/AudioRuntimeStateSubsystemSpec");

	UAudioRuntimeStateSubsystem* Subsystem = nullptr;
	UWorld* World = nullptr;
	FAudioDevice* AudioDevice = nullptr;
	TArray<TStrongObjectPtr<USoundMix>> PushedMixes;
	// The device keys class overrides by raw pointer and keeps them until cleared, so each case clears what it set.
	TArray<TPair<TStrongObjectPtr<USoundMix>, TStrongObjectPtr<USoundClass>>> MixClassOverrides;
	TArray<TStrongObjectPtr<USoundClass>> TransientClasses;
	TArray<TStrongObjectPtr<USoundSubmix>> RegisteredSubmixes;
	// Effect instances only hold weak pointers to their presets, and GC can run while a latent test waits.
	TArray<TStrongObjectPtr<USoundEffectSubmixPreset>> TransientPresets;
	TArray<TWeakObjectPtr<UObject>> CreatedAssets;
	TArray<TStrongObjectPtr<UAudioComponent>> AudioComponents;
	// The realtime audio controls save to the user's editor settings, so each case puts them back.
	bool bSavedRealTimeAudioMuted = true;
	float SavedRealTimeAudioVolume = 1.0f;
	TArray<TStrongObjectPtr<UAudioComponent>> BusRoutingComponents;

	// Registers the class with the audio device, as any edit does.
	USoundClass* NewRegisteredSoundClass(float Volume)
	{
		USoundClass* SoundClass = NewObject<USoundClass>();
		TransientClasses.Emplace(SoundClass);
		SoundClass->Properties.Volume = Volume;
		FPropertyChangedEvent ChangedEvent(FindFProperty<FProperty>(USoundClass::StaticClass(), GET_MEMBER_NAME_CHECKED(USoundClass, Properties)));
		static_cast<UObject*>(SoundClass)->PostEditChangeProperty(ChangedEvent);
		return SoundClass;
	}

	USoundMix* NewDuckingMix(USoundClass* SoundClass, float VolumeAdjuster)
	{
		USoundMix* SoundMix = NewObject<USoundMix>();
		SoundMix->FadeInTime = 0.0f;
		FSoundClassAdjuster& Adjuster = SoundMix->SoundClassEffects.AddDefaulted_GetRef();
		Adjuster.SoundClassObject = SoundClass;
		Adjuster.VolumeAdjuster = VolumeAdjuster;
		return SoundMix;
	}

	template<typename TAsset, typename TFactory>
	TAsset* NewAsset(const TCHAR* Prefix)
	{
		const FString Name = FString::Printf(TEXT("%s_Spec_%s"), Prefix, *FGuid::NewGuid().ToString(EGuidFormats::Short));
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		TAsset* Asset = Cast<TAsset>(AssetTools.CreateAsset(Name, AssetFolder, TAsset::StaticClass(), NewObject<TFactory>()));
		CreatedAssets.Add(Asset);
		return Asset;
	}

	void SetMixClassOverride(USoundMix* SoundMix, USoundClass* SoundClass, float Volume, float Pitch, float FadeInTime)
	{
		MixClassOverrides.Emplace(TStrongObjectPtr<USoundMix>(SoundMix), TStrongObjectPtr<USoundClass>(SoundClass));
		UGameplayStatics::SetSoundMixClassOverride(World, SoundMix, SoundClass, Volume, Pitch, FadeInTime, true /* bApplyToChildren */);
	}

	FAudioSoundMixClassOverride GetSoundMixClassOverride(USoundMix* SoundMix, USoundClass* SoundClass)
	{
		FAudioSoundMixClassOverride ClassOverride;
		const FString Raised = CaptureErrors([this, SoundMix, SoundClass, &ClassOverride]()
		{
			ClassOverride = Subsystem->GetSoundMixClassOverride(World, SoundMix, SoundClass);
		});
		TestEqual(TEXT("Raised error"), Raised, FString());
		return ClassOverride;
	}

	// No fade out, so clearing the mix removes it straight away.
	void PushMix(USoundMix* SoundMix)
	{
		SoundMix->FadeOutTime = 0.0f;
		PushedMixes.AddUnique(TStrongObjectPtr<USoundMix>(SoundMix));
		UGameplayStatics::PushSoundMixModifier(World, SoundMix);
	}

	// Stands in for the editor tick, which is what applies mixes to class properties.
	void UpdateAudioDevice()
	{
		AudioDevice->Update(true /* bGameTicking */);
	}

	const FAudioActiveSoundMix* FindActiveMix(const TArray<FAudioActiveSoundMix>& ActiveSoundMixes, const USoundMix* SoundMix)
	{
		return ActiveSoundMixes.FindByPredicate([SoundMix](const FAudioActiveSoundMix& ActiveSoundMix)
		{
			return ActiveSoundMix.SoundMix == SoundMix;
		});
	}

	// RaiseScriptError only reports from inside a script frame, which a direct C++ call doesn't have.
	FString CaptureErrors(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}

	TArray<FAudioActiveSoundMix> GetActiveSoundMixes()
	{
		TArray<FAudioActiveSoundMix> ActiveSoundMixes;
		const FString Raised = CaptureErrors([this, &ActiveSoundMixes]()
		{
			ActiveSoundMixes = Subsystem->GetActiveSoundMixes(World);
		});
		TestEqual(TEXT("Raised error"), Raised, FString());
		return ActiveSoundMixes;
	}

	float GetCurrentVolume(USoundClass* SoundClass)
	{
		float Volume = 0.0f;
		const FString Raised = CaptureErrors([this, SoundClass, &Volume]()
		{
			Volume = Subsystem->GetSoundClassCurrentProperties(World, SoundClass).Volume;
		});
		TestEqual(TEXT("Raised error"), Raised, FString());
		return Volume;
	}

	void ExpectRaise(TFunction<void()>&& Call, const FString& Expected)
	{
		AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		const FString Raised = CaptureErrors(MoveTemp(Call));
		TestTrue(FString::Printf(TEXT("Raised the expected script error (got '%s')"), *Raised), Raised.Contains(Expected));
	}

	void ExpectNoRaise(TFunction<void()>&& Call)
	{
		TestEqual(TEXT("Raised error"), CaptureErrors(MoveTemp(Call)), FString());
	}

#if ENABLE_AUDIO_DEBUG
	Audio::FAudioDebugger* Debugger = nullptr;

	// Unique names, since solo and mute are matched by name and Sound Class names match on any part.
	template<typename TObject>
	TObject* NewUniquelyNamed(const TCHAR* Prefix, UObject* Outer = GetTransientPackage())
	{
		const FName Name(FString::Printf(TEXT("%s_Spec_%s"), Prefix, *FGuid::NewGuid().ToString(EGuidFormats::Short)));
		TObject* Object = NewObject<TObject>(Outer, Name);
		TransientObjects.Emplace(Object);
		return Object;
	}

	// The audio thread's copy, which is what playback uses. With no audio thread, the game thread may read it.
	void QuerySoundClass(const USoundClass* SoundClass, bool& bOutIsSoloed, bool& bOutIsMuted)
	{
		FString Reason;
		bOutIsSoloed = false;
		bOutIsMuted = false;
		if (!TestFalse(TEXT("Audio thread running"), IsAudioThreadRunning()))
		{
			return;
		}
		Debugger->QuerySoloMuteSoundClass(SoundClass->GetName(), bOutIsSoloed, bOutIsMuted, Reason);
	}

	void QuerySubmix(const USoundSubmixBase* Submix, bool& bOutIsSoloed, bool& bOutIsMuted)
	{
		FString Reason;
		bOutIsSoloed = false;
		bOutIsMuted = false;
		if (!TestFalse(TEXT("Audio thread running"), IsAudioThreadRunning()))
		{
			return;
		}
		Debugger->QuerySoloMuteSubmix(Submix->GetName(), bOutIsSoloed, bOutIsMuted, Reason);
	}

	void QuerySoundWave(const USoundWave* SoundWave, bool& bOutIsSoloed, bool& bOutIsMuted)
	{
		FString Reason;
		bOutIsSoloed = false;
		bOutIsMuted = false;
		if (!TestFalse(TEXT("Audio thread running"), IsAudioThreadRunning()))
		{
			return;
		}
		Debugger->QuerySoloMuteSoundWave(SoundWave->GetName(), bOutIsSoloed, bOutIsMuted, Reason);
	}
#endif // ENABLE_AUDIO_DEBUG
	TArray<TStrongObjectPtr<UObject>> TransientObjects;

	USoundEffectSubmixPreset* NewSubmixPreset()
	{
		USoundEffectSubmixPreset* Preset = NewObject<USubmixEffectReverbPreset>();
		TransientPresets.Emplace(Preset);
		return Preset;
	}

	USoundSubmix* RegisterSubmix(USoundSubmix* Submix)
	{
		RegisteredSubmixes.Emplace(Submix);
		AudioDevice->RegisterSoundSubmix(Submix, true /* bInit */);
		return Submix;
	}

	USoundSubmix* NewRegisteredSubmix(const TArray<USoundEffectSubmixPreset*>& EffectChain)
	{
		USoundSubmix* Submix = NewObject<USoundSubmix>();
		Submix->SubmixEffectChain = EffectChain;
		return RegisterSubmix(Submix);
	}

	FAudioSubmixEffectChain GetSubmixEffectChain(USoundSubmix* Submix)
	{
		FAudioSubmixEffectChain SubmixEffectChain;
		const FString Raised = CaptureErrors([this, Submix, &SubmixEffectChain]()
		{
			SubmixEffectChain = Subsystem->GetSubmixEffectChain(World, Submix);
		});
		TestEqual(TEXT("Raised error"), Raised, FString());
		return SubmixEffectChain;
	}

	bool IsEffectChain(USoundSubmix* Submix, const TArray<TObjectPtr<USoundEffectSubmixPreset>>& Expected, bool bExpectOverride)
	{
		const FAudioSubmixEffectChain SubmixEffectChain = GetSubmixEffectChain(Submix);
		return SubmixEffectChain.EffectChain == Expected && SubmixEffectChain.bIsOverrideActive == bExpectOverride;
	}

	// Override changes are queued for the audio render thread, so poll until it has run them. Then, if given, runs instead of
	// Done once Condition holds; a timeout always finishes the test, so nothing is left ticking after it ends.
	void WaitUntil(const FString& What, TFunction<bool()>&& Condition, const FDoneDelegate& Done, TFunction<void()>&& Then = nullptr)
	{
		const double Deadline = FPlatformTime::Seconds() + 5.0;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, What, Condition = MoveTemp(Condition), Deadline, Done, Then = MoveTemp(Then)](float)
		{
			if (Condition())
			{
				if (Then)
				{
					Then();
				}
				else
				{
					Done.Execute();
				}
				return false;
			}
			if (FPlatformTime::Seconds() > Deadline)
			{
				AddError(FString::Printf(TEXT("Timed out waiting until %s"), *What));
				Done.Execute();
				return false;
			}
			return true;
		}));
	}

	FAudioSubmixAnalysisState GetSubmixAnalysisState(USoundSubmix* Submix)
	{
		FAudioSubmixAnalysisState AnalysisState;
		const FString Raised = CaptureErrors([this, Submix, &AnalysisState]()
		{
			AnalysisState = Subsystem->GetSubmixAnalysisState(World, Submix);
		});
		TestEqual(TEXT("Raised error"), Raised, FString());
		return AnalysisState;
	}

	void DenyAssetFolder(TFunction<void()>&& WhileDenied)
	{
		const FName Owner("AudioRuntimeStateSubsystemSpec");
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		AssetTools.GetFolderPermissionList()->AddDenyListItem(Owner, AssetFolder);
		ON_SCOPE_EXIT
		{
			AssetTools.GetFolderPermissionList()->UnregisterOwner(Owner);
		};
		WhileDenied();
	}

END_DEFINE_SPEC(FAudioRuntimeStateSubsystemSpec)

void FAudioRuntimeStateSubsystemSpec::Define()
{
	BeforeEach([this]()
	{
		Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAudioRuntimeStateSubsystem>() : nullptr;
		World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		AudioDevice = World ? World->GetAudioDeviceRaw() : nullptr;
		TestNotNull(TEXT("Subsystem"), Subsystem);
		TestNotNull(TEXT("Audio device"), AudioDevice);
#if ENABLE_AUDIO_DEBUG
		Debugger = GEngine && GEngine->GetAudioDeviceManager() ? &GEngine->GetAudioDeviceManager()->GetDebugger() : nullptr;
		TestNotNull(TEXT("Audio debugger"), Debugger);
		// Solo and mute are global, so start from none.
		if (Debugger)
		{
			Debugger->ClearMutesAndSolos();
		}
#endif // ENABLE_AUDIO_DEBUG
	});

	AfterEach([this]()
	{
		for (const TStrongObjectPtr<UAudioComponent>& AudioComponent : AudioComponents)
		{
			if (AudioComponent)
			{
				AudioComponent->Stop();
				AudioComponent->DestroyComponent();
			}
		}
		AudioComponents.Reset();

		// The device holds on to applied mixes, so clear them before anything is deleted.
		if (AudioDevice)
		{
			for (const TStrongObjectPtr<USoundMix>& SoundMix : PushedMixes)
			{
				AudioDevice->ClearSoundMixModifier(SoundMix.Get());
			}
			for (const TStrongObjectPtr<USoundSubmix>& Submix : RegisteredSubmixes)
			{
				AudioDevice->UnregisterSoundSubmix(Submix.Get(), false /* bReparentChildren */);
			}
			FAudioCommandFence Fence;
			Fence.BeginFence();
			Fence.Wait();

			// PushMix mixes have no fade out, so clearing them above already marked their overrides unapplied, and an unapplied
			// override is removed as soon as it's cleared.
			for (const TPair<TStrongObjectPtr<USoundMix>, TStrongObjectPtr<USoundClass>>& Pair : MixClassOverrides)
			{
				AudioDevice->ClearSoundMixClassOverride(Pair.Key.Get(), Pair.Value.Get(), 0.0f /* FadeOutTime */);
			}
			for (const TPair<TStrongObjectPtr<USoundMix>, TStrongObjectPtr<USoundClass>>& Pair : MixClassOverrides)
			{
				TestFalse(TEXT("Class overrides left on the audio device"), AudioDevice->GetSoundMixClassEffectOverrides().Contains(Pair.Key.Get()));
			}
		}
		MixClassOverrides.Reset();
		PushedMixes.Reset();
		TransientClasses.Reset();
#if ENABLE_AUDIO_DEBUG
		if (Debugger)
		{
			Debugger->ClearMutesAndSolos();
		}
#endif // ENABLE_AUDIO_DEBUG
		TransientObjects.Reset();
		RegisteredSubmixes.Reset();
		TransientPresets.Reset();

		TArray<UObject*> ToDelete;
		for (const TWeakObjectPtr<UObject>& Asset : CreatedAssets)
		{
			if (Asset.IsValid())
			{
				ToDelete.Add(Asset.Get());
			}
		}
		ObjectTools::ForceDeleteObjects(ToDelete, false /* bShowConfirmation */);
		CreatedAssets.Reset();
	});

	// Activated reverbs and the editor listener outlive the test on the editor's audio device, so each test puts back what it
	// changes.
	Describe(TEXT("GetActivatedReverbEffects"), [this]()
	{
		It(TEXT("lists activated reverbs highest priority first"), [this]()
		{
			const FName LowTag(*FString::Printf(TEXT("Low_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short)));
			const FName HighTag(*FString::Printf(TEXT("High_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short)));
			UReverbEffect* LowEffect = NewObject<UReverbEffect>(GetTransientPackage(), NAME_None, RF_Transient);
			UReverbEffect* HighEffect = NewObject<UReverbEffect>(GetTransientPackage(), NAME_None, RF_Transient);
			ON_SCOPE_EXIT
			{
				UGameplayStatics::DeactivateReverbEffect(World, LowTag);
				UGameplayStatics::DeactivateReverbEffect(World, HighTag);
			};
			UGameplayStatics::ActivateReverbEffect(World, LowEffect, LowTag, 1.0f, 0.25f, 0.0f);
			UGameplayStatics::ActivateReverbEffect(World, HighEffect, HighTag, 5.0f, 0.75f, 0.0f);

			TArray<FAudioActivatedReverb> ActivatedReverbs;
			const FString Raised = CaptureErrors([this, &ActivatedReverbs]() { ActivatedReverbs = Subsystem->GetActivatedReverbEffects(World); });
			TestEqual(TEXT("Raised error"), Raised, FString());

			const int32 LowIndex = ActivatedReverbs.IndexOfByPredicate([LowTag](const FAudioActivatedReverb& Reverb) { return Reverb.Tag == LowTag; });
			const int32 HighIndex = ActivatedReverbs.IndexOfByPredicate([HighTag](const FAudioActivatedReverb& Reverb) { return Reverb.Tag == HighTag; });
			if (!TestTrue(TEXT("Both reverbs listed"), LowIndex != INDEX_NONE && HighIndex != INDEX_NONE))
			{
				return;
			}
			TestTrue(TEXT("Higher priority first"), HighIndex < LowIndex);
			TestTrue(TEXT("High effect"), ActivatedReverbs[HighIndex].ReverbSettings.ReverbEffect == HighEffect);
			TestEqual(TEXT("High priority"), ActivatedReverbs[HighIndex].Priority, 5.0f);
			TestEqual(TEXT("High volume"), ActivatedReverbs[HighIndex].ReverbSettings.Volume, 0.75f);
			TestTrue(TEXT("Low effect"), ActivatedReverbs[LowIndex].ReverbSettings.ReverbEffect == LowEffect);
		});

		It(TEXT("drops a reverb once it is deactivated"), [this]()
		{
			const FName Tag(*FString::Printf(TEXT("Reverb_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short)));
			UGameplayStatics::ActivateReverbEffect(World, NewObject<UReverbEffect>(GetTransientPackage(), NAME_None, RF_Transient), Tag, 1.0f, 0.5f, 0.0f);
			UGameplayStatics::DeactivateReverbEffect(World, Tag);

			TArray<FAudioActivatedReverb> ActivatedReverbs;
			const FString Raised = CaptureErrors([this, &ActivatedReverbs]() { ActivatedReverbs = Subsystem->GetActivatedReverbEffects(World); });
			TestEqual(TEXT("Raised error"), Raised, FString());
			TestFalse(TEXT("Deactivated reverb listed"), ActivatedReverbs.ContainsByPredicate([Tag](const FAudioActivatedReverb& Reverb) { return Reverb.Tag == Tag; }));
		});

		It(TEXT("hides an effect the user cannot see, but keeps its tag"), [this]()
		{
			const FName Tag(*FString::Printf(TEXT("Hidden_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short)));
			UReverbEffect* HiddenEffect = NewAsset<UReverbEffect, UReverbEffectFactory>(TEXT("Reverb"));
			ON_SCOPE_EXIT
			{
				UGameplayStatics::DeactivateReverbEffect(World, Tag);
			};
			UGameplayStatics::ActivateReverbEffect(World, HiddenEffect, Tag, 1.0f, 0.5f, 0.0f);

			DenyAssetFolder([this, Tag]()
			{
				TArray<FAudioActivatedReverb> ActivatedReverbs;
				const FString Raised = CaptureErrors([this, &ActivatedReverbs]() { ActivatedReverbs = Subsystem->GetActivatedReverbEffects(World); });
				TestEqual(TEXT("Raised error"), Raised, FString());
				const FAudioActivatedReverb* Reverb = ActivatedReverbs.FindByPredicate([Tag](const FAudioActivatedReverb& Candidate) { return Candidate.Tag == Tag; });
				if (TestNotNull(TEXT("Hidden reverb's tag listed"), Reverb))
				{
					TestNull(TEXT("Hidden effect"), Reverb->ReverbSettings.ReverbEffect.Get());
				}
			});
		});

		It(TEXT("rejects a null world context"), [this]()
		{
			ExpectRaise([this]() { Subsystem->GetActivatedReverbEffects(nullptr); }, TEXT("GetActivatedReverbEffects: WorldContextObject must not be None"));
		});

		It(TEXT("rejects a world that does not play audio"), [this]()
		{
			const bool bAllowedAudioPlayback = World->bAllowAudioPlayback;
			World->bAllowAudioPlayback = false;
			ON_SCOPE_EXIT
			{
				World->bAllowAudioPlayback = bAllowedAudioPlayback;
			};

			ExpectRaise([this]() { Subsystem->GetActivatedReverbEffects(World); }, TEXT("does not play audio"));
		});
	});

	Describe(TEXT("GetListenerAudioVolumeReverb"), [this]()
	{
		// Far from anything a test level might hold.
		static const FVector VolumeLocation(0.0, 0.0, -500000.0);

		// Moves the first listener into World, and returns how to put its transform back. The level viewport re-sets it as it
		// ticks anyway.
		auto PlaceListener = [this](const FVector& Location) -> TFunction<void()>
		{
			const FListenerProxy PreviousListener = AudioDevice->ListenerProxies.IsEmpty() ? FListenerProxy() : AudioDevice->ListenerProxies[0];
			AudioDevice->SetListener(World, 0, FTransform(Location), 0.0f);
			return [this, PreviousListener]()
			{
				AudioDevice->SetListener(World, 0, PreviousListener.Transform, 0.0f);
			};
		};

		auto SpawnAudioVolume = [this](UReverbEffect* ReverbEffect, float Priority) -> AAudioVolume*
		{
			FActorSpawnParameters SpawnParams;
			SpawnParams.ObjectFlags = RF_Transient;
			AAudioVolume* AudioVolume = World->SpawnActor<AAudioVolume>(VolumeLocation, FRotator::ZeroRotator, SpawnParams);
			if (!TestNotNull(TEXT("Audio Volume"), AudioVolume))
			{
				return nullptr;
			}
			UActorFactory::CreateBrushForVolumeActor(AudioVolume, NewObject<UCubeBuilder>());
			FReverbSettings ReverbSettings;
			ReverbSettings.ReverbEffect = ReverbEffect;
			ReverbSettings.Volume = 0.8f;
			AudioVolume->SetReverbSettings(ReverbSettings);
			AudioVolume->SetPriority(Priority);
			return AudioVolume;
		};

		It(TEXT("reports the Audio Volume holding the listener"), [this, PlaceListener, SpawnAudioVolume]()
		{
			UReverbEffect* ReverbEffect = NewObject<UReverbEffect>(GetTransientPackage(), NAME_None, RF_Transient);
			AAudioVolume* AudioVolume = SpawnAudioVolume(ReverbEffect, 3.0f);
			if (!AudioVolume)
			{
				return;
			}
			ON_SCOPE_EXIT
			{
				World->DestroyActor(AudioVolume);
			};
			const TFunction<void()> RestoreListener = PlaceListener(VolumeLocation);
			ON_SCOPE_EXIT
			{
				RestoreListener();
			};

			FAudioVolumeReverb VolumeReverb;
			const FString Raised = CaptureErrors([this, &VolumeReverb]() { VolumeReverb = Subsystem->GetListenerAudioVolumeReverb(World); });
			TestEqual(TEXT("Raised error"), Raised, FString());
			TestTrue(TEXT("Audio Volume"), VolumeReverb.AudioVolume == AudioVolume);
			TestEqual(TEXT("Priority"), VolumeReverb.Priority, 3.0f);
			TestTrue(TEXT("Reverb Effect"), VolumeReverb.ReverbSettings.ReverbEffect == ReverbEffect);
			TestEqual(TEXT("Volume"), VolumeReverb.ReverbSettings.Volume, 0.8f);
		});

		It(TEXT("reports a volume's own settings when it doesn't apply reverb"), [this, PlaceListener, SpawnAudioVolume]()
		{
			AAudioVolume* AudioVolume = SpawnAudioVolume(NewObject<UReverbEffect>(GetTransientPackage(), NAME_None, RF_Transient), 3.0f);
			if (!AudioVolume)
			{
				return;
			}
			ON_SCOPE_EXIT
			{
				World->DestroyActor(AudioVolume);
			};
			FReverbSettings ReverbSettings = AudioVolume->GetReverbSettings();
			ReverbSettings.bApplyReverb = false;
			AudioVolume->SetReverbSettings(ReverbSettings);
			const TFunction<void()> RestoreListener = PlaceListener(VolumeLocation);
			ON_SCOPE_EXIT
			{
				RestoreListener();
			};

			FAudioVolumeReverb VolumeReverb;
			const FString Raised = CaptureErrors([this, &VolumeReverb]() { VolumeReverb = Subsystem->GetListenerAudioVolumeReverb(World); });
			TestEqual(TEXT("Raised error"), Raised, FString());
			TestTrue(TEXT("Audio Volume"), VolumeReverb.AudioVolume == AudioVolume);
			TestFalse(TEXT("Applies reverb"), VolumeReverb.ReverbSettings.bApplyReverb);
		});

		It(TEXT("reports no Audio Volume when none holds the listener"), [this, PlaceListener, SpawnAudioVolume]()
		{
			AAudioVolume* AudioVolume = SpawnAudioVolume(NewObject<UReverbEffect>(GetTransientPackage(), NAME_None, RF_Transient), 3.0f);
			if (!AudioVolume)
			{
				return;
			}
			ON_SCOPE_EXIT
			{
				World->DestroyActor(AudioVolume);
			};
			const TFunction<void()> RestoreListener = PlaceListener(VolumeLocation + FVector(100000.0, 0.0, 0.0));
			ON_SCOPE_EXIT
			{
				RestoreListener();
			};

			FAudioVolumeReverb VolumeReverb;
			const FString Raised = CaptureErrors([this, &VolumeReverb]() { VolumeReverb = Subsystem->GetListenerAudioVolumeReverb(World); });
			TestEqual(TEXT("Raised error"), Raised, FString());
			TestNull(TEXT("Audio Volume"), VolumeReverb.AudioVolume.Get());
		});

		It(TEXT("hides a Reverb Effect the user cannot see"), [this, PlaceListener, SpawnAudioVolume]()
		{
			AAudioVolume* AudioVolume = SpawnAudioVolume(NewAsset<UReverbEffect, UReverbEffectFactory>(TEXT("Reverb")), 3.0f);
			if (!AudioVolume)
			{
				return;
			}
			ON_SCOPE_EXIT
			{
				World->DestroyActor(AudioVolume);
			};
			const TFunction<void()> RestoreListener = PlaceListener(VolumeLocation);
			ON_SCOPE_EXIT
			{
				RestoreListener();
			};

			DenyAssetFolder([this, AudioVolume]()
			{
				FAudioVolumeReverb VolumeReverb;
				const FString Raised = CaptureErrors([this, &VolumeReverb]() { VolumeReverb = Subsystem->GetListenerAudioVolumeReverb(World); });
				TestEqual(TEXT("Raised error"), Raised, FString());
				TestTrue(TEXT("Audio Volume"), VolumeReverb.AudioVolume == AudioVolume);
				TestNull(TEXT("Hidden Reverb Effect"), VolumeReverb.ReverbSettings.ReverbEffect.Get());
			});
		});

		It(TEXT("rejects a world with no listener"), [this]()
		{
			TArray<uint32> PreviousWorldIDs;
			for (FListenerProxy& Listener : AudioDevice->ListenerProxies)
			{
				PreviousWorldIDs.Add(Listener.WorldID);
				Listener.WorldID = INDEX_NONE;
			}
			ON_SCOPE_EXIT
			{
				for (int32 Index = 0; Index < PreviousWorldIDs.Num(); ++Index)
				{
					AudioDevice->ListenerProxies[Index].WorldID = PreviousWorldIDs[Index];
				}
			};

			ExpectRaise([this]() { Subsystem->GetListenerAudioVolumeReverb(World); }, FString::Printf(TEXT("world '%s' has no listener"), *World->GetName()));
		});

		It(TEXT("rejects a null world context"), [this]()
		{
			ExpectRaise([this]() { Subsystem->GetListenerAudioVolumeReverb(nullptr); }, TEXT("GetListenerAudioVolumeReverb: WorldContextObject must not be None"));
		});
	});

	Describe(TEXT("GetActiveSoundMixes"), [this]()
	{
		// Both functions read audio-thread state from the game thread, which is only safe while the editor has no audio thread.
		// The raise for a running audio thread isn't tested: starting one inside the editor would affect every other test.
		It(TEXT("runs where audio has no thread of its own"), [this]()
		{
			TestFalse(TEXT("Audio thread running"), IsAudioThreadRunning());
		});

		It(TEXT("counts each push of a mix"), [this]()
		{
			USoundMix* SoundMix = NewDuckingMix(NewRegisteredSoundClass(1.0f), 0.5f);
			PushMix(SoundMix);
			PushMix(SoundMix);

			const TArray<FAudioActiveSoundMix> ActiveSoundMixes = GetActiveSoundMixes();
			const FAudioActiveSoundMix* ActiveSoundMix = FindActiveMix(ActiveSoundMixes, SoundMix);
			if (!TestNotNull(TEXT("Pushed mix is listed"), ActiveSoundMix))
			{
				return;
			}
			TestEqual(TEXT("Push count"), ActiveSoundMix->PushCount, 2);
			TestEqual(TEXT("Passive push count"), ActiveSoundMix->PassivePushCount, 0);
			TestFalse(TEXT("Is base mix"), ActiveSoundMix->bIsBaseSoundMix);
		});

		It(TEXT("reports the mix fully faded in once the device updates"), [this]()
		{
			USoundMix* SoundMix = NewDuckingMix(NewRegisteredSoundClass(1.0f), 0.5f);
			PushMix(SoundMix);
			UpdateAudioDevice();

			const TArray<FAudioActiveSoundMix> ActiveSoundMixes = GetActiveSoundMixes();
			const FAudioActiveSoundMix* ActiveSoundMix = FindActiveMix(ActiveSoundMixes, SoundMix);
			if (TestNotNull(TEXT("Pushed mix is listed"), ActiveSoundMix))
			{
				TestEqual(TEXT("Fade amount"), ActiveSoundMix->FadeAmount, 1.0f);
			}
		});

		// Far above any EQ Priority the project's own mixes are likely to use.
		static constexpr float HighEQPriority = 1000000.0f;

		It(TEXT("makes the highest EQ Priority mix the EQ mix"), [this]()
		{
			USoundMix* LowMix = NewDuckingMix(NewRegisteredSoundClass(1.0f), 0.5f);
			LowMix->EQPriority = HighEQPriority;
			USoundMix* HighMix = NewDuckingMix(NewRegisteredSoundClass(1.0f), 0.5f);
			HighMix->EQPriority = HighEQPriority + 1.0f;
			PushMix(LowMix);
			PushMix(HighMix);

			const TArray<FAudioActiveSoundMix> ActiveSoundMixes = GetActiveSoundMixes();
			const FAudioActiveSoundMix* ActiveLowMix = FindActiveMix(ActiveSoundMixes, LowMix);
			const FAudioActiveSoundMix* ActiveHighMix = FindActiveMix(ActiveSoundMixes, HighMix);
			if (!ActiveLowMix || !ActiveHighMix)
			{
				TestNotNull(TEXT("Lower priority mix is listed"), ActiveLowMix);
				TestNotNull(TEXT("Higher priority mix is listed"), ActiveHighMix);
				return;
			}
			TestFalse(TEXT("Lower priority mix is the EQ mix"), ActiveLowMix->bIsCurrentEQMix);
			TestTrue(TEXT("Higher priority mix is the EQ mix"), ActiveHighMix->bIsCurrentEQMix);
			TestEqual(TEXT("EQ mixes"), ActiveSoundMixes.FilterByPredicate([](const FAudioActiveSoundMix& ActiveSoundMix)
			{
				return ActiveSoundMix.bIsCurrentEQMix;
			}).Num(), 1);
		});

		It(TEXT("keeps the earlier mix as the EQ mix when priorities tie"), [this]()
		{
			USoundMix* FirstMix = NewDuckingMix(NewRegisteredSoundClass(1.0f), 0.5f);
			FirstMix->EQPriority = HighEQPriority;
			USoundMix* SecondMix = NewDuckingMix(NewRegisteredSoundClass(1.0f), 0.5f);
			SecondMix->EQPriority = HighEQPriority;
			PushMix(FirstMix);
			PushMix(SecondMix);

			const TArray<FAudioActiveSoundMix> ActiveSoundMixes = GetActiveSoundMixes();
			const FAudioActiveSoundMix* ActiveFirstMix = FindActiveMix(ActiveSoundMixes, FirstMix);
			const FAudioActiveSoundMix* ActiveSecondMix = FindActiveMix(ActiveSoundMixes, SecondMix);
			if (!ActiveFirstMix || !ActiveSecondMix)
			{
				TestNotNull(TEXT("First mix is listed"), ActiveFirstMix);
				TestNotNull(TEXT("Second mix is listed"), ActiveSecondMix);
				return;
			}
			TestTrue(TEXT("First mix is the EQ mix"), ActiveFirstMix->bIsCurrentEQMix);
			TestFalse(TEXT("Second mix is the EQ mix"), ActiveSecondMix->bIsCurrentEQMix);
		});

		It(TEXT("hands the EQ mix on once it is cleared"), [this]()
		{
			USoundMix* LowMix = NewDuckingMix(NewRegisteredSoundClass(1.0f), 0.5f);
			LowMix->EQPriority = HighEQPriority;
			USoundMix* HighMix = NewDuckingMix(NewRegisteredSoundClass(1.0f), 0.5f);
			HighMix->EQPriority = HighEQPriority + 1.0f;
			PushMix(LowMix);
			PushMix(HighMix);
			AudioDevice->ClearSoundMixModifier(HighMix);

			const TArray<FAudioActiveSoundMix> ActiveSoundMixes = GetActiveSoundMixes();
			const FAudioActiveSoundMix* ActiveLowMix = FindActiveMix(ActiveSoundMixes, LowMix);
			if (TestNotNull(TEXT("Remaining mix is listed"), ActiveLowMix))
			{
				TestTrue(TEXT("Remaining mix is the EQ mix"), ActiveLowMix->bIsCurrentEQMix);
			}
		});

		It(TEXT("drops a mix once it is cleared"), [this]()
		{
			USoundMix* SoundMix = NewDuckingMix(NewRegisteredSoundClass(1.0f), 0.5f);
			PushMix(SoundMix);
			AudioDevice->ClearSoundMixModifier(SoundMix);

			TestNull(TEXT("Cleared mix is listed"), FindActiveMix(GetActiveSoundMixes(), SoundMix));
		});

		It(TEXT("leaves out mixes the user cannot see"), [this]()
		{
			USoundMix* SoundMix = NewAsset<USoundMix, USoundMixFactory>(TEXT("Mix"));
			PushMix(SoundMix);

			DenyAssetFolder([this, SoundMix]()
			{
				TestNull(TEXT("Hidden mix is listed"), FindActiveMix(GetActiveSoundMixes(), SoundMix));
			});
		});

		It(TEXT("rejects a null world context"), [this]()
		{
			ExpectRaise([this]() { Subsystem->GetActiveSoundMixes(nullptr); }, TEXT("GetActiveSoundMixes: WorldContextObject must not be None"));
		});

		It(TEXT("rejects an object that is not in a world"), [this]()
		{
			USoundMix* SoundMix = NewObject<USoundMix>();
			ExpectRaise([this, SoundMix]() { Subsystem->GetActiveSoundMixes(SoundMix); }, TEXT("is not in a world"));
		});

		It(TEXT("rejects a world that does not play audio"), [this]()
		{
			const bool bAllowedAudioPlayback = World->bAllowAudioPlayback;
			World->bAllowAudioPlayback = false;
			ON_SCOPE_EXIT
			{
				World->bAllowAudioPlayback = bAllowedAudioPlayback;
			};

			ExpectRaise([this]() { Subsystem->GetActiveSoundMixes(World); }, FString::Printf(TEXT("world '%s' does not play audio"), *World->GetName()));
		});
	});

	Describe(TEXT("GetSoundMixClassOverride"), [this]()
	{
		It(TEXT("reports an override with its targets and fade before the mix is pushed"), [this]()
		{
			USoundMix* SoundMix = NewObject<USoundMix>();
			USoundClass* SoundClass = NewRegisteredSoundClass(1.0f);
			SetMixClassOverride(SoundMix, SoundClass, 0.5f, 0.8f, 2.0f);

			const FAudioSoundMixClassOverride ClassOverride = GetSoundMixClassOverride(SoundMix, SoundClass);
			TestTrue(TEXT("Sound Class"), ClassOverride.SoundClass == SoundClass);
			TestEqual(TEXT("Volume adjuster"), ClassOverride.VolumeAdjuster, 0.5f);
			TestEqual(TEXT("Pitch adjuster"), ClassOverride.PitchAdjuster, 0.8f);
			TestTrue(TEXT("Applies to children"), ClassOverride.bApplyToChildren);
			TestEqual(TEXT("Fade time"), ClassOverride.FadeTime, 2.0f);
			TestFalse(TEXT("Applied"), ClassOverride.bIsApplied);
			TestEqual(TEXT("Current volume"), ClassOverride.CurrentVolume, 1.0f);
			TestFalse(TEXT("Clearing"), ClassOverride.bIsClearing);
		});

		It(TEXT("reports no override for a class the mix doesn't override"), [this]()
		{
			USoundMix* SoundMix = NewObject<USoundMix>();
			SetMixClassOverride(SoundMix, NewRegisteredSoundClass(1.0f), 0.5f, 0.8f, 0.0f);

			TestNull(TEXT("Sound Class"), GetSoundMixClassOverride(SoundMix, NewRegisteredSoundClass(1.0f)).SoundClass.Get());
			const FAudioSoundMixClassOverride OtherMix = GetSoundMixClassOverride(NewObject<USoundMix>(), NewRegisteredSoundClass(1.0f));
			TestNull(TEXT("Sound Class for another mix"), OtherMix.SoundClass.Get());
		});

		It(TEXT("reports an override as applied while the mix is pushed, and not once it's popped"), [this]()
		{
			USoundMix* SoundMix = NewObject<USoundMix>();
			SoundMix->FadeInTime = 0.0f;
			USoundClass* SoundClass = NewRegisteredSoundClass(1.0f);
			PushMix(SoundMix);
			SetMixClassOverride(SoundMix, SoundClass, 0.5f, 0.8f, 0.0f);
			UpdateAudioDevice();

			const FAudioSoundMixClassOverride Applied = GetSoundMixClassOverride(SoundMix, SoundClass);
			TestTrue(TEXT("Applied"), Applied.bIsApplied);
			TestEqual(TEXT("Current volume"), Applied.CurrentVolume, 0.5f);
			TestEqual(TEXT("Current pitch"), Applied.CurrentPitch, 0.8f);

			UGameplayStatics::PopSoundMixModifier(World, SoundMix);
			UpdateAudioDevice();

			const FAudioSoundMixClassOverride Popped = GetSoundMixClassOverride(SoundMix, SoundClass);
			TestTrue(TEXT("Kept after pop"), Popped.SoundClass == SoundClass);
			TestFalse(TEXT("Applied after pop"), Popped.bIsApplied);
			TestEqual(TEXT("Current volume after pop"), Popped.CurrentVolume, 1.0f);
		});

		It(TEXT("shows an applied override clearing, then drops it"), [this]()
		{
			USoundMix* SoundMix = NewObject<USoundMix>();
			SoundMix->FadeInTime = 0.0f;
			USoundClass* SoundClass = NewRegisteredSoundClass(1.0f);
			PushMix(SoundMix);
			SetMixClassOverride(SoundMix, SoundClass, 0.5f, 0.8f, 0.0f);
			UpdateAudioDevice();
			UGameplayStatics::ClearSoundMixClassOverride(World, SoundMix, SoundClass, 0.0f);

			const FAudioSoundMixClassOverride Clearing = GetSoundMixClassOverride(SoundMix, SoundClass);
			TestTrue(TEXT("Clearing"), Clearing.bIsClearing);
			TestEqual(TEXT("Clears to"), Clearing.VolumeAdjuster, 1.0f);

			UpdateAudioDevice();
			TestNull(TEXT("Dropped once cleared"), GetSoundMixClassOverride(SoundMix, SoundClass).SoundClass.Get());
		});

		It(TEXT("drops an override that was never applied as soon as it is cleared"), [this]()
		{
			USoundMix* SoundMix = NewObject<USoundMix>();
			USoundClass* SoundClass = NewRegisteredSoundClass(1.0f);
			SetMixClassOverride(SoundMix, SoundClass, 0.5f, 0.8f, 1.0f);
			UGameplayStatics::ClearSoundMixClassOverride(World, SoundMix, SoundClass, 1.0f);

			TestNull(TEXT("No override"), GetSoundMixClassOverride(SoundMix, SoundClass).SoundClass.Get());
		});

		It(TEXT("rejects a null mix or class"), [this]()
		{
			ExpectRaise([this]() { Subsystem->GetSoundMixClassOverride(World, nullptr, NewRegisteredSoundClass(1.0f)); },
				TEXT("GetSoundMixClassOverride: SoundMix must not be None"));
			ExpectRaise([this]() { Subsystem->GetSoundMixClassOverride(World, NewObject<USoundMix>(), nullptr); },
				TEXT("GetSoundMixClassOverride: SoundClass must not be None"));
		});

		It(TEXT("rejects a mix the user cannot see"), [this]()
		{
			USoundMix* HiddenMix = NewAsset<USoundMix, USoundMixFactory>(TEXT("Mix"));
			DenyAssetFolder([this, HiddenMix]()
			{
				ExpectRaise([this, HiddenMix]() { Subsystem->GetSoundMixClassOverride(World, HiddenMix, NewRegisteredSoundClass(1.0f)); },
					TEXT("is not accessible"));
			});
		});

		It(TEXT("rejects a class the user cannot see"), [this]()
		{
			USoundClass* HiddenClass = NewAsset<USoundClass, USoundClassFactory>(TEXT("Class"));
			DenyAssetFolder([this, HiddenClass]()
			{
				ExpectRaise([this, HiddenClass]() { Subsystem->GetSoundMixClassOverride(World, NewObject<USoundMix>(), HiddenClass); },
					TEXT("is not accessible"));
			});
		});

		It(TEXT("rejects a null world context"), [this]()
		{
			ExpectRaise([this]() { Subsystem->GetSoundMixClassOverride(nullptr, NewObject<USoundMix>(), NewRegisteredSoundClass(1.0f)); },
				TEXT("GetSoundMixClassOverride: WorldContextObject must not be None"));
		});
	});

	Describe(TEXT("GetSoundClassCurrentProperties"), [this]()
	{
		It(TEXT("applies a pushed mix's adjuster once the device updates"), [this]()
		{
			USoundClass* SoundClass = NewRegisteredSoundClass(0.8f);
			PushMix(NewDuckingMix(SoundClass, 0.5f));
			UpdateAudioDevice();

			TestEqual(TEXT("Volume"), GetCurrentVolume(SoundClass), 0.4f, UE_KINDA_SMALL_NUMBER);
		});

		It(TEXT("returns the authored volume with no mix applied"), [this]()
		{
			USoundClass* SoundClass = NewRegisteredSoundClass(0.8f);
			UpdateAudioDevice();

			TestEqual(TEXT("Volume"), GetCurrentVolume(SoundClass), 0.8f, UE_KINDA_SMALL_NUMBER);
		});

		It(TEXT("rejects a null sound class"), [this]()
		{
			ExpectRaise([this]() { Subsystem->GetSoundClassCurrentProperties(World, nullptr); }, TEXT("GetSoundClassCurrentProperties: SoundClass must not be None"));
		});

		It(TEXT("rejects a sound class the audio device has not registered"), [this]()
		{
			USoundClass* SoundClass = NewObject<USoundClass>();
			ExpectRaise([this, SoundClass]() { Subsystem->GetSoundClassCurrentProperties(World, SoundClass); }, TEXT("the audio device doesn't know"));
		});

		It(TEXT("rejects a sound class the user cannot see"), [this]()
		{
			USoundClass* SoundClass = NewAsset<USoundClass, USoundClassFactory>(TEXT("SC"));

			DenyAssetFolder([this, SoundClass]()
			{
				ExpectRaise([this, SoundClass]() { Subsystem->GetSoundClassCurrentProperties(World, SoundClass); }, TEXT("is not accessible"));
			});
		});

		It(TEXT("rejects a world that does not play audio"), [this]()
		{
			USoundClass* SoundClass = NewRegisteredSoundClass(1.0f);
			const bool bAllowedAudioPlayback = World->bAllowAudioPlayback;
			World->bAllowAudioPlayback = false;
			ON_SCOPE_EXIT
			{
				World->bAllowAudioPlayback = bAllowedAudioPlayback;
			};

			ExpectRaise([this, SoundClass]() { Subsystem->GetSoundClassCurrentProperties(World, SoundClass); }, TEXT("does not play audio"));
		});
	});

#if ENABLE_AUDIO_DEBUG
	Describe(TEXT("SoundClassSoloAndMute"), [this]()
	{
		It(TEXT("solos a sound class and mutes the others"), [this]()
		{
			USoundClass* Soloed = NewUniquelyNamed<USoundClass>(TEXT("SC"));
			USoundClass* Other = NewUniquelyNamed<USoundClass>(TEXT("SC"));
			ExpectNoRaise([this, Soloed]() { Subsystem->SetSoundClassSolo(Soloed, true); });

			bool bIsSoloed = false;
			ExpectNoRaise([this, Soloed, &bIsSoloed]() { bIsSoloed = Subsystem->IsSoundClassSoloed(Soloed); });
			TestTrue(TEXT("Is soloed"), bIsSoloed);

			bool bIsMuted = false;
			QuerySoundClass(Soloed, bIsSoloed, bIsMuted);
			TestTrue(TEXT("Playback solos the class"), bIsSoloed);
			QuerySoundClass(Other, bIsSoloed, bIsMuted);
			TestTrue(TEXT("Playback mutes other classes"), bIsMuted);
		});

		It(TEXT("unsolos a sound class"), [this]()
		{
			USoundClass* SoundClass = NewUniquelyNamed<USoundClass>(TEXT("SC"));
			ExpectNoRaise([this, SoundClass]() { Subsystem->SetSoundClassSolo(SoundClass, true); });
			ExpectNoRaise([this, SoundClass]() { Subsystem->SetSoundClassSolo(SoundClass, false); });

			TestFalse(TEXT("Is soloed"), Subsystem->IsSoundClassSoloed(SoundClass));
			bool bIsSoloed = false;
			bool bIsMuted = false;
			QuerySoundClass(NewUniquelyNamed<USoundClass>(TEXT("SC")), bIsSoloed, bIsMuted);
			TestFalse(TEXT("Playback mutes other classes"), bIsMuted);
		});

		It(TEXT("mutes and unmutes a sound class"), [this]()
		{
			USoundClass* SoundClass = NewUniquelyNamed<USoundClass>(TEXT("SC"));
			ExpectNoRaise([this, SoundClass]() { Subsystem->SetSoundClassMute(SoundClass, true); });

			TestTrue(TEXT("Is muted"), Subsystem->IsSoundClassMuted(SoundClass));
			bool bIsSoloed = false;
			bool bIsMuted = false;
			QuerySoundClass(SoundClass, bIsSoloed, bIsMuted);
			TestTrue(TEXT("Playback mutes the class"), bIsMuted);

			ExpectNoRaise([this, SoundClass]() { Subsystem->SetSoundClassMute(SoundClass, false); });
			TestFalse(TEXT("Is muted after unmute"), Subsystem->IsSoundClassMuted(SoundClass));
			QuerySoundClass(SoundClass, bIsSoloed, bIsMuted);
			TestFalse(TEXT("Playback mutes the class after unmute"), bIsMuted);
		});

		It(TEXT("reports a solo toggled from the editor"), [this]()
		{
			USoundClass* First = NewUniquelyNamed<USoundClass>(TEXT("SC"));
			USoundClass* Second = NewUniquelyNamed<USoundClass>(TEXT("SC"));
			Debugger->ToggleSoloSoundClass(First->GetFName());
			Debugger->ToggleSoloSoundClass(Second->GetFName(), true /* bExclusive */);

			TestFalse(TEXT("First is soloed"), Subsystem->IsSoundClassSoloed(First));
			TestTrue(TEXT("Second is soloed"), Subsystem->IsSoundClassSoloed(Second));
			bool bIsSoloed = false;
			bool bIsMuted = false;
			QuerySoundClass(First, bIsSoloed, bIsMuted);
			TestTrue(TEXT("Playback mutes the first"), bIsMuted);
		});

		It(TEXT("clears solos and mutes"), [this]()
		{
			USoundClass* Soloed = NewUniquelyNamed<USoundClass>(TEXT("SC"));
			USoundClass* Muted = NewUniquelyNamed<USoundClass>(TEXT("SC"));
			Subsystem->SetSoundClassSolo(Soloed, true);
			Subsystem->SetSoundClassMute(Muted, true);
			ExpectNoRaise([this]() { Subsystem->ClearSoloAndMute(); });

			TestFalse(TEXT("Is soloed"), Subsystem->IsSoundClassSoloed(Soloed));
			TestFalse(TEXT("Is muted"), Subsystem->IsSoundClassMuted(Muted));
			TestFalse(TEXT("Any solo or mute active"), Debugger->IsMuteOrSoloActive());
		});

		It(TEXT("rejects a null sound class"), [this]()
		{
			ExpectRaise([this]() { Subsystem->SetSoundClassSolo(nullptr, true); }, TEXT("SetSoundClassSolo: SoundClass must not be None"));
			ExpectRaise([this]() { Subsystem->IsSoundClassMuted(nullptr); }, TEXT("IsSoundClassMuted: SoundClass must not be None"));
		});

		It(TEXT("rejects a sound class the user cannot see"), [this]()
		{
			USoundClass* SoundClass = NewAsset<USoundClass, USoundClassFactory>(TEXT("SC"));

			const FName Owner(TEXT("AudioRuntimeStateSubsystemSpec"));
			IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
			AssetTools.GetFolderPermissionList()->AddDenyListItem(Owner, AssetFolder);
			ON_SCOPE_EXIT
			{
				AssetTools.GetFolderPermissionList()->UnregisterOwner(Owner);
			};

			ExpectRaise([this, SoundClass]() { Subsystem->SetSoundClassMute(SoundClass, true); }, TEXT("SetSoundClassMute: '"));
			TestFalse(TEXT("Is muted"), Debugger->IsSoundClassExplicitlyMuted(SoundClass->GetFName()));
			ExpectRaise([this, SoundClass]() { Subsystem->IsSoundClassSoloed(SoundClass); }, TEXT("is not accessible"));
		});
	});

	Describe(TEXT("SubmixSoloAndMute"), [this]()
	{
		It(TEXT("solos a submix chain and mutes the rest"), [this]()
		{
			USoundSubmix* Parent = NewUniquelyNamed<USoundSubmix>(TEXT("Submix"));
			USoundSubmix* Child = NewUniquelyNamed<USoundSubmix>(TEXT("Submix"));
			USoundSubmix* Other = NewUniquelyNamed<USoundSubmix>(TEXT("Submix"));
			Child->ParentSubmix = Parent;
			Other->ParentSubmix = NewUniquelyNamed<USoundSubmix>(TEXT("Submix"));
			ExpectNoRaise([this, Child]() { Subsystem->SetSubmixSolo(Child, true); });

			TestTrue(TEXT("Child is soloed"), Subsystem->IsSubmixSoloed(Child));
			TestFalse(TEXT("Parent is soloed explicitly"), Subsystem->IsSubmixSoloed(Parent));

			bool bIsSoloed = false;
			bool bIsMuted = false;
			QuerySubmix(Parent, bIsSoloed, bIsMuted);
			TestTrue(TEXT("Playback solos the parent"), bIsSoloed);
			QuerySubmix(Other, bIsSoloed, bIsMuted);
			TestTrue(TEXT("Playback mutes other submixes"), bIsMuted);

			ExpectNoRaise([this, Child]() { Subsystem->SetSubmixSolo(Child, false); });
			TestFalse(TEXT("Child is soloed after unsolo"), Subsystem->IsSubmixSoloed(Child));
			QuerySubmix(Other, bIsSoloed, bIsMuted);
			TestFalse(TEXT("Playback mutes other submixes after unsolo"), bIsMuted);
		});

		It(TEXT("mutes and unmutes a submix"), [this]()
		{
			USoundSubmix* Submix = NewUniquelyNamed<USoundSubmix>(TEXT("Submix"));
			ExpectNoRaise([this, Submix]() { Subsystem->SetSubmixMute(Submix, true); });

			TestTrue(TEXT("Is muted"), Subsystem->IsSubmixMuted(Submix));
			bool bIsSoloed = false;
			bool bIsMuted = false;
			QuerySubmix(Submix, bIsSoloed, bIsMuted);
			TestTrue(TEXT("Playback mutes the submix"), bIsMuted);

			ExpectNoRaise([this, Submix]() { Subsystem->SetSubmixMute(Submix, false); });
			TestFalse(TEXT("Is muted after unmute"), Subsystem->IsSubmixMuted(Submix));
		});

		It(TEXT("mutes but does not solo an endpoint submix"), [this]()
		{
			UEndpointSubmix* Endpoint = NewUniquelyNamed<UEndpointSubmix>(TEXT("Endpoint"));
			ExpectRaise([this, Endpoint]() { Subsystem->SetSubmixSolo(Endpoint, true); }, TEXT("SetSubmixSolo: '"));
			TestFalse(TEXT("Is soloed"), Debugger->IsSubmixExplicitlySoloed(Endpoint->GetFName()));

			ExpectNoRaise([this, Endpoint]() { Subsystem->SetSubmixMute(Endpoint, true); });
			TestTrue(TEXT("Is muted"), Subsystem->IsSubmixMuted(Endpoint));
		});

		It(TEXT("clears solos and mutes"), [this]()
		{
			USoundSubmix* Soloed = NewUniquelyNamed<USoundSubmix>(TEXT("Submix"));
			USoundSubmix* Muted = NewUniquelyNamed<USoundSubmix>(TEXT("Submix"));
			Subsystem->SetSubmixSolo(Soloed, true);
			Subsystem->SetSubmixMute(Muted, true);
			ExpectNoRaise([this]() { Subsystem->ClearSoloAndMute(); });

			TestFalse(TEXT("Is soloed"), Subsystem->IsSubmixSoloed(Soloed));
			TestFalse(TEXT("Is muted"), Subsystem->IsSubmixMuted(Muted));
			TestFalse(TEXT("Any submix solo or mute active"), Debugger->IsSubmixMuteOrSoloActive());
		});

		It(TEXT("rejects a null submix"), [this]()
		{
			ExpectRaise([this]() { Subsystem->SetSubmixMute(nullptr, true); }, TEXT("SetSubmixMute: Submix must not be None"));
			ExpectRaise([this]() { Subsystem->IsSubmixSoloed(nullptr); }, TEXT("IsSubmixSoloed: Submix must not be None"));
		});

		It(TEXT("rejects a submix the user cannot see"), [this]()
		{
			USoundSubmix* Submix = NewAsset<USoundSubmix, USoundSubmixFactory>(TEXT("Submix"));

			const FName Owner(TEXT("AudioRuntimeStateSubsystemSpec"));
			IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
			AssetTools.GetFolderPermissionList()->AddDenyListItem(Owner, AssetFolder);
			ON_SCOPE_EXIT
			{
				AssetTools.GetFolderPermissionList()->UnregisterOwner(Owner);
			};

			ExpectRaise([this, Submix]() { Subsystem->SetSubmixSolo(Submix, true); }, TEXT("is not accessible"));
			TestFalse(TEXT("Is soloed"), Debugger->IsSubmixExplicitlySoloed(Submix->GetFName()));
		});
	});

	Describe(TEXT("SoundWaveAndCueSoloAndMute"), [this]()
	{
		It(TEXT("solos a sound wave and mutes the others"), [this]()
		{
			USoundWave* Soloed = NewUniquelyNamed<USoundWave>(TEXT("Wave"));
			USoundWave* Other = NewUniquelyNamed<USoundWave>(TEXT("Wave"));
			ExpectNoRaise([this, Soloed]() { Subsystem->SetSoundWaveSolo(Soloed, true); });
			TestTrue(TEXT("Is soloed"), Subsystem->IsSoundWaveSoloed(Soloed));
			TestFalse(TEXT("Other is soloed"), Subsystem->IsSoundWaveSoloed(Other));
			TestFalse(TEXT("Other is muted"), Subsystem->IsSoundWaveMuted(Other));

			bool bIsSoloed = false;
			bool bIsMuted = false;
			QuerySoundWave(Soloed, bIsSoloed, bIsMuted);
			TestTrue(TEXT("Playback solos the wave"), bIsSoloed);
			QuerySoundWave(Other, bIsSoloed, bIsMuted);
			TestTrue(TEXT("Playback mutes other waves"), bIsMuted);

			ExpectNoRaise([this, Soloed]() { Subsystem->SetSoundWaveSolo(Soloed, false); });
			TestFalse(TEXT("Is soloed after unsolo"), Subsystem->IsSoundWaveSoloed(Soloed));
			QuerySoundWave(Other, bIsSoloed, bIsMuted);
			TestFalse(TEXT("Playback mutes other waves after unsolo"), bIsMuted);
		});

		It(TEXT("mutes and unmutes a sound wave"), [this]()
		{
			USoundWave* SoundWave = NewUniquelyNamed<USoundWave>(TEXT("Wave"));
			ExpectNoRaise([this, SoundWave]() { Subsystem->SetSoundWaveMute(SoundWave, true); });
			TestTrue(TEXT("Is muted"), Subsystem->IsSoundWaveMuted(SoundWave));

			bool bIsSoloed = false;
			bool bIsMuted = false;
			QuerySoundWave(SoundWave, bIsSoloed, bIsMuted);
			TestTrue(TEXT("Playback mutes the wave"), bIsMuted);

			ExpectNoRaise([this, SoundWave]() { Subsystem->SetSoundWaveMute(SoundWave, false); });
			TestFalse(TEXT("Is muted after unmute"), Subsystem->IsSoundWaveMuted(SoundWave));
			QuerySoundWave(SoundWave, bIsSoloed, bIsMuted);
			TestFalse(TEXT("Playback mutes the wave after unmute"), bIsMuted);
		});

		It(TEXT("solos and mutes a sound cue"), [this]()
		{
			USoundCue* Soloed = NewUniquelyNamed<USoundCue>(TEXT("Cue"));
			USoundCue* Muted = NewUniquelyNamed<USoundCue>(TEXT("Cue"));
			ExpectNoRaise([this, Soloed]() { Subsystem->SetSoundCueSolo(Soloed, true); });
			ExpectNoRaise([this, Muted]() { Subsystem->SetSoundCueMute(Muted, true); });
			TestTrue(TEXT("Is soloed"), Subsystem->IsSoundCueSoloed(Soloed));
			TestTrue(TEXT("Is muted"), Subsystem->IsSoundCueMuted(Muted));
			TestFalse(TEXT("Soloed cue is muted"), Subsystem->IsSoundCueMuted(Soloed));
			if (TestFalse(TEXT("Audio thread running"), IsAudioThreadRunning()))
			{
				TestTrue(TEXT("Playback solos the cue"), Debugger->IsSoloSoundCue(Soloed->GetFName()));
			}

			ExpectNoRaise([this, Soloed]() { Subsystem->SetSoundCueSolo(Soloed, false); });
			ExpectNoRaise([this, Muted]() { Subsystem->SetSoundCueMute(Muted, false); });
			TestFalse(TEXT("Is soloed after unsolo"), Subsystem->IsSoundCueSoloed(Soloed));
			TestFalse(TEXT("Is muted after unmute"), Subsystem->IsSoundCueMuted(Muted));
			TestFalse(TEXT("Any solo or mute active"), Debugger->IsMuteOrSoloActive());
		});

		It(TEXT("reports a solo or mute set from the editor"), [this]()
		{
			USoundWave* SoundWave = NewUniquelyNamed<USoundWave>(TEXT("Wave"));
			USoundCue* SoundCue = NewUniquelyNamed<USoundCue>(TEXT("Cue"));
			Debugger->ToggleSoloSoundWave(SoundWave->GetFName());
			Debugger->ToggleMuteSoundCue(SoundCue->GetFName());

			TestTrue(TEXT("Wave is soloed"), Subsystem->IsSoundWaveSoloed(SoundWave));
			TestTrue(TEXT("Cue is muted"), Subsystem->IsSoundCueMuted(SoundCue));
		});

		It(TEXT("clears wave and cue solos and mutes"), [this]()
		{
			USoundWave* SoloedWave = NewUniquelyNamed<USoundWave>(TEXT("Wave"));
			USoundWave* MutedWave = NewUniquelyNamed<USoundWave>(TEXT("Wave"));
			USoundCue* SoloedCue = NewUniquelyNamed<USoundCue>(TEXT("Cue"));
			USoundCue* MutedCue = NewUniquelyNamed<USoundCue>(TEXT("Cue"));
			Subsystem->SetSoundWaveSolo(SoloedWave, true);
			Subsystem->SetSoundWaveMute(MutedWave, true);
			Subsystem->SetSoundCueSolo(SoloedCue, true);
			Subsystem->SetSoundCueMute(MutedCue, true);
			ExpectNoRaise([this]() { Subsystem->ClearSoloAndMute(); });

			TestFalse(TEXT("Wave is soloed"), Subsystem->IsSoundWaveSoloed(SoloedWave));
			TestFalse(TEXT("Wave is muted"), Subsystem->IsSoundWaveMuted(MutedWave));
			TestFalse(TEXT("Cue is soloed"), Subsystem->IsSoundCueSoloed(SoloedCue));
			TestFalse(TEXT("Cue is muted"), Subsystem->IsSoundCueMuted(MutedCue));
			TestFalse(TEXT("Any solo or mute active"), Debugger->IsMuteOrSoloActive());
		});

		It(TEXT("rejects a null sound wave or cue"), [this]()
		{
			ExpectRaise([this]() { Subsystem->SetSoundWaveSolo(nullptr, true); }, TEXT("SetSoundWaveSolo: SoundWave must not be None"));
			ExpectRaise([this]() { Subsystem->SetSoundCueMute(nullptr, true); }, TEXT("SetSoundCueMute: SoundCue must not be None"));
			ExpectRaise([this]() { Subsystem->IsSoundWaveMuted(nullptr); }, TEXT("IsSoundWaveMuted: SoundWave must not be None"));
			ExpectRaise([this]() { Subsystem->IsSoundCueSoloed(nullptr); }, TEXT("IsSoundCueSoloed: SoundCue must not be None"));
		});

		It(TEXT("rejects a sound cue the user cannot see"), [this]()
		{
			USoundCue* SoundCue = NewAsset<USoundCue, USoundCueFactoryNew>(TEXT("Cue"));
			DenyAssetFolder([this, SoundCue]()
			{
				ExpectRaise([this, SoundCue]() { Subsystem->SetSoundCueSolo(SoundCue, true); }, TEXT("is not accessible"));
				ExpectRaise([this, SoundCue]() { Subsystem->IsSoundCueMuted(SoundCue); }, TEXT("is not accessible"));
			});
			TestFalse(TEXT("Is soloed"), Subsystem->IsSoundCueSoloed(SoundCue));
		});
	});
#endif // ENABLE_AUDIO_DEBUG

	Describe(TEXT("GetSubmixEffectChain"), [this]()
	{
		It(TEXT("reports the submix's own chain with no override"), [this]()
		{
			USoundEffectSubmixPreset* Preset = NewSubmixPreset();
			USoundSubmix* Submix = NewRegisteredSubmix({ Preset });

			const FAudioSubmixEffectChain SubmixEffectChain = GetSubmixEffectChain(Submix);
			TestTrue(TEXT("Own chain"), SubmixEffectChain.EffectChain == TArray<TObjectPtr<USoundEffectSubmixPreset>>({ Preset }));
			TestFalse(TEXT("Override active"), SubmixEffectChain.bIsOverrideActive);
		});

		It(TEXT("reports an empty chain for a submix without effects"), [this]()
		{
			const FAudioSubmixEffectChain SubmixEffectChain = GetSubmixEffectChain(NewRegisteredSubmix({}));
			TestEqual(TEXT("Chain length"), SubmixEffectChain.EffectChain.Num(), 0);
			TestFalse(TEXT("Override active"), SubmixEffectChain.bIsOverrideActive);
		});

		LatentIt(TEXT("reports an override once audio has applied it"), FTimespan::FromSeconds(10.0), [this](const FDoneDelegate& Done)
		{
			USoundSubmix* Submix = NewRegisteredSubmix({ NewSubmixPreset() });
			USoundEffectSubmixPreset* OverridePreset = NewSubmixPreset();
			UAudioMixerBlueprintLibrary::SetSubmixEffectChainOverride(World, Submix, { OverridePreset }, 0.0f);

			WaitUntil(TEXT("the override is reported"), [this, Submix, OverridePreset]()
			{
				return IsEffectChain(Submix, { OverridePreset }, true /* bExpectOverride */);
			}, Done);
		});

		// Two waits in a row, so the timeout covers both.
		LatentIt(TEXT("reports the submix's own chain again once the override is cleared"), FTimespan::FromSeconds(15.0), [this](const FDoneDelegate& Done)
		{
			USoundEffectSubmixPreset* OwnPreset = NewSubmixPreset();
			USoundSubmix* Submix = NewRegisteredSubmix({ OwnPreset });
			USoundEffectSubmixPreset* OverridePreset = NewSubmixPreset();
			UAudioMixerBlueprintLibrary::SetSubmixEffectChainOverride(World, Submix, { OverridePreset }, 0.0f);

			// The submix reports its own chain before the override applies too, so wait for the override first.
			WaitUntil(TEXT("the override is reported"), [this, Submix, OverridePreset]()
			{
				return IsEffectChain(Submix, { OverridePreset }, true /* bExpectOverride */);
			}, Done, [this, Submix, OwnPreset, Done]()
			{
				UAudioMixerBlueprintLibrary::ClearSubmixEffectChainOverride(World, Submix, 0.0f);
				WaitUntil(TEXT("the submix's own chain is reported"), [this, Submix, OwnPreset]()
				{
					return IsEffectChain(Submix, { OwnPreset }, false /* bExpectOverride */);
				}, Done);
			});
		});

		// Adding an effect to a submix with no chain starts a chain that is neither the submix's own nor an override.
		LatentIt(TEXT("doesn't count an effect added at runtime as an override"), FTimespan::FromSeconds(10.0), [this](const FDoneDelegate& Done)
		{
			USoundSubmix* Submix = NewRegisteredSubmix({});
			USoundEffectSubmixPreset* AddedPreset = NewSubmixPreset();
			UAudioMixerBlueprintLibrary::AddSubmixEffect(World, Submix, AddedPreset);

			WaitUntil(TEXT("the added effect is reported"), [this, Submix, AddedPreset]()
			{
				return IsEffectChain(Submix, { AddedPreset }, false /* bExpectOverride */);
			}, Done);
		});

		It(TEXT("leaves out presets the user cannot see"), [this]()
		{
			USoundSubmixEffectFactory* Factory = NewObject<USoundSubmixEffectFactory>();
			Factory->SoundEffectSubmixPresetClass = USubmixEffectReverbPreset::StaticClass();
			const FString Name = FString::Printf(TEXT("SubmixPreset_Spec_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short));
			IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
			USoundEffectSubmixPreset* HiddenPreset = Cast<USoundEffectSubmixPreset>(AssetTools.CreateAsset(Name, AssetFolder, USubmixEffectReverbPreset::StaticClass(), Factory));
			CreatedAssets.Add(HiddenPreset);
			if (!TestNotNull(TEXT("Preset asset"), HiddenPreset))
			{
				return;
			}

			USoundEffectSubmixPreset* VisiblePreset = NewSubmixPreset();
			USoundSubmix* Submix = NewRegisteredSubmix({ HiddenPreset, VisiblePreset });

			DenyAssetFolder([this, Submix, VisiblePreset]()
			{
				const FAudioSubmixEffectChain SubmixEffectChain = GetSubmixEffectChain(Submix);
				TestTrue(TEXT("Only the visible preset"), SubmixEffectChain.EffectChain == TArray<TObjectPtr<USoundEffectSubmixPreset>>({ VisiblePreset }));
			});
		});

		It(TEXT("rejects a null submix"), [this]()
		{
			ExpectRaise([this]() { Subsystem->GetSubmixEffectChain(World, nullptr); }, TEXT("GetSubmixEffectChain: Submix must not be None"));
		});

		It(TEXT("rejects a submix the audio device has not registered"), [this]()
		{
			USoundSubmix* Submix = NewObject<USoundSubmix>();
			ExpectRaise([this, Submix]() { Subsystem->GetSubmixEffectChain(World, Submix); }, TEXT("the audio device doesn't know"));
		});

		It(TEXT("rejects a submix the user cannot see"), [this]()
		{
			USoundSubmix* Submix = RegisterSubmix(NewAsset<USoundSubmix, USoundSubmixFactory>(TEXT("Submix")));

			DenyAssetFolder([this, Submix]()
			{
				ExpectRaise([this, Submix]() { Subsystem->GetSubmixEffectChain(World, Submix); }, TEXT("is not accessible"));
			});
		});

		It(TEXT("rejects a null world context"), [this]()
		{
			USoundSubmix* Submix = NewRegisteredSubmix({});
			ExpectRaise([this, Submix]() { Subsystem->GetSubmixEffectChain(nullptr, Submix); }, TEXT("GetSubmixEffectChain: WorldContextObject must not be None"));
		});

		It(TEXT("rejects a world that does not play audio"), [this]()
		{
			USoundSubmix* Submix = NewRegisteredSubmix({});
			const bool bAllowedAudioPlayback = World->bAllowAudioPlayback;
			World->bAllowAudioPlayback = false;
			ON_SCOPE_EXIT
			{
				World->bAllowAudioPlayback = bAllowedAudioPlayback;
			};

			ExpectRaise([this, Submix]() { Subsystem->GetSubmixEffectChain(World, Submix); }, TEXT("does not play audio"));
		});
	});

	Describe(TEXT("GetAudioBusesRegisteredToSubmix"), [this]()
	{
		const auto GetAudioBuses = [this](USoundSubmix* Submix)
		{
			TArray<UAudioBus*> AudioBuses;
			const FString Raised = CaptureErrors([this, Submix, &AudioBuses]()
			{
				AudioBuses = Subsystem->GetAudioBusesRegisteredToSubmix(World, Submix);
			});
			TestEqual(TEXT("Raised error"), Raised, FString());
			return AudioBuses;
		};

		It(TEXT("lists buses in the order they were registered"), [this, GetAudioBuses]()
		{
			USoundSubmix* Submix = NewRegisteredSubmix({});
			UAudioBus* First = NewObject<UAudioBus>();
			UAudioBus* Second = NewObject<UAudioBus>();
			UAudioMixerBlueprintLibrary::RegisterAudioBusToSubmix(World, Submix, First);
			UAudioMixerBlueprintLibrary::RegisterAudioBusToSubmix(World, Submix, Second);

			TestTrue(TEXT("Buses"), GetAudioBuses(Submix) == TArray<UAudioBus*>({ First, Second }));
		});

		It(TEXT("lists a bus registered twice once, as the device keeps one registration"), [this, GetAudioBuses]()
		{
			USoundSubmix* Submix = NewRegisteredSubmix({});
			UAudioBus* AudioBus = NewObject<UAudioBus>();
			UAudioMixerBlueprintLibrary::RegisterAudioBusToSubmix(World, Submix, AudioBus);
			UAudioMixerBlueprintLibrary::RegisterAudioBusToSubmix(World, Submix, AudioBus);

			TestTrue(TEXT("Buses"), GetAudioBuses(Submix) == TArray<UAudioBus*>({ AudioBus }));
		});

		It(TEXT("drops a bus once it is unregistered"), [this, GetAudioBuses]()
		{
			USoundSubmix* Submix = NewRegisteredSubmix({});
			UAudioBus* Kept = NewObject<UAudioBus>();
			UAudioBus* Dropped = NewObject<UAudioBus>();
			UAudioMixerBlueprintLibrary::RegisterAudioBusToSubmix(World, Submix, Kept);
			UAudioMixerBlueprintLibrary::RegisterAudioBusToSubmix(World, Submix, Dropped);
			UAudioMixerBlueprintLibrary::UnregisterAudioBusFromSubmix(World, Submix, Dropped);

			TestTrue(TEXT("Buses"), GetAudioBuses(Submix) == TArray<UAudioBus*>({ Kept }));
		});

		It(TEXT("forgets registrations when the submix gets a new instance"), [this, GetAudioBuses]()
		{
			USoundSubmix* Submix = NewRegisteredSubmix({});
			UAudioMixerBlueprintLibrary::RegisterAudioBusToSubmix(World, Submix, NewObject<UAudioBus>());
			AudioDevice->UnregisterSoundSubmix(Submix, false /* bReparentChildren */);
			AudioDevice->RegisterSoundSubmix(Submix, true /* bInit */);

			TestTrue(TEXT("No buses"), GetAudioBuses(Submix).IsEmpty());
		});

		It(TEXT("leaves out buses the user cannot see"), [this, GetAudioBuses]()
		{
			USoundSubmix* Submix = NewRegisteredSubmix({});
			UAudioBus* VisibleBus = NewObject<UAudioBus>();
			UAudioBus* HiddenBus = NewAsset<UAudioBus, UAudioBusFactory>(TEXT("Bus"));
			UAudioMixerBlueprintLibrary::RegisterAudioBusToSubmix(World, Submix, VisibleBus);
			UAudioMixerBlueprintLibrary::RegisterAudioBusToSubmix(World, Submix, HiddenBus);

			DenyAssetFolder([this, Submix, VisibleBus, GetAudioBuses]()
			{
				TestTrue(TEXT("Only the visible bus"), GetAudioBuses(Submix) == TArray<UAudioBus*>({ VisibleBus }));
			});
		});

		It(TEXT("rejects a null submix"), [this]()
		{
			ExpectRaise([this]() { Subsystem->GetAudioBusesRegisteredToSubmix(World, nullptr); },
				TEXT("GetAudioBusesRegisteredToSubmix: Submix must not be None"));
		});

		It(TEXT("rejects a submix the audio device has not registered"), [this]()
		{
			USoundSubmix* Submix = NewObject<USoundSubmix>();
			ExpectRaise([this, Submix]() { Subsystem->GetAudioBusesRegisteredToSubmix(World, Submix); }, TEXT("the audio device doesn't know"));
		});

		It(TEXT("rejects a submix the user cannot see"), [this]()
		{
			USoundSubmix* Submix = RegisterSubmix(NewAsset<USoundSubmix, USoundSubmixFactory>(TEXT("Submix")));

			DenyAssetFolder([this, Submix]()
			{
				ExpectRaise([this, Submix]() { Subsystem->GetAudioBusesRegisteredToSubmix(World, Submix); }, TEXT("is not accessible"));
			});
		});

		It(TEXT("rejects a null world context"), [this]()
		{
			USoundSubmix* Submix = NewRegisteredSubmix({});
			ExpectRaise([this, Submix]() { Subsystem->GetAudioBusesRegisteredToSubmix(nullptr, Submix); },
				TEXT("GetAudioBusesRegisteredToSubmix: WorldContextObject must not be None"));
		});

		It(TEXT("rejects a world that does not play audio"), [this]()
		{
			USoundSubmix* Submix = NewRegisteredSubmix({});
			const bool bAllowedAudioPlayback = World->bAllowAudioPlayback;
			World->bAllowAudioPlayback = false;
			ON_SCOPE_EXIT
			{
				World->bAllowAudioPlayback = bAllowedAudioPlayback;
			};

			ExpectRaise([this, Submix]() { Subsystem->GetAudioBusesRegisteredToSubmix(World, Submix); }, TEXT("does not play audio"));
		});
	});

	Describe(TEXT("GetAudioComponentSubmixSends"), [this]()
	{
		// A procedural wave plays silence for as long as a test needs, and its sends are the test's to set.
		const auto NewAudioComponent = [this](const TArray<FSoundSubmixSendInfo>& SoundSends)
		{
			USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>();
			Wave->SetSampleRate(48000);
			Wave->NumChannels = 1;
			Wave->Duration = INDEFINITELY_LOOPING_DURATION;
			Wave->bLooping = true;
			Wave->SoundSubmixSends = SoundSends;

			UAudioComponent* AudioComponent =
				UGameplayStatics::CreateSound2D(World, Wave, 1.0f, 1.0f, 0.0f, nullptr, false, false /* bAutoDestroy */);
			if (TestNotNull(TEXT("Audio component"), AudioComponent))
			{
				AudioComponents.Emplace(AudioComponent);
			}
			return AudioComponent;
		};

		const auto Send = [](USoundSubmix* Submix, float SendLevel)
		{
			FSoundSubmixSendInfo SendInfo;
			SendInfo.SoundSubmix = Submix;
			SendInfo.SendLevel = SendLevel;
			return SendInfo;
		};

		const auto IsSends = [this](const UAudioComponent* AudioComponent, const TArray<TPair<USoundSubmix*, float>>& Expected)
		{
			TArray<FSoundSubmixSendInfo> SubmixSends;
			const FString Raised = CaptureErrors([this, AudioComponent, &SubmixSends]()
			{
				SubmixSends = Subsystem->GetAudioComponentSubmixSends(AudioComponent);
			});
			TestEqual(TEXT("Raised error"), Raised, FString());

			if (SubmixSends.Num() != Expected.Num())
			{
				return false;
			}
			for (int32 Index = 0; Index < Expected.Num(); ++Index)
			{
				if (SubmixSends[Index].SoundSubmix != Expected[Index].Key || SubmixSends[Index].SendLevel != Expected[Index].Value)
				{
					return false;
				}
			}
			return true;
		};

		It(TEXT("merges set_submix_send levels into the sound's sends before it plays"), [this, NewAudioComponent, Send, IsSends]()
		{
			USoundSubmix* SoundSubmix = NewObject<USoundSubmix>();
			USoundSubmix* AddedSubmix = NewObject<USoundSubmix>();
			UAudioComponent* AudioComponent = NewAudioComponent({ Send(SoundSubmix, 0.5f) });
			AudioComponent->SetSubmixSend(SoundSubmix, 0.25f);
			AudioComponent->SetSubmixSend(AddedSubmix, 0.75f);

			TestTrue(TEXT("Sends"), IsSends(AudioComponent, { { SoundSubmix, 0.25f }, { AddedSubmix, 0.75f } }));
		});

		It(TEXT("reads the playing sound's sends, including ones set before and after play"), [this, NewAudioComponent, Send, IsSends]()
		{
			USoundSubmix* SoundSubmix = NewObject<USoundSubmix>();
			USoundSubmix* AddedSubmix = NewObject<USoundSubmix>();
			UAudioComponent* AudioComponent = NewAudioComponent({ Send(SoundSubmix, 0.5f) });
			AudioComponent->SetSubmixSend(AddedSubmix, 0.75f);
			AudioComponent->Play();
			AudioComponent->SetSubmixSend(SoundSubmix, 0.1f);

			TestTrue(TEXT("Playing"), AudioComponent->IsPlaying());
			TestTrue(TEXT("Sends"), IsSends(AudioComponent, { { SoundSubmix, 0.1f }, { AddedSubmix, 0.75f } }));
		});

		It(TEXT("falls back to the sound's own sends once stopped"), [this, NewAudioComponent, Send, IsSends]()
		{
			USoundSubmix* SoundSubmix = NewObject<USoundSubmix>();
			UAudioComponent* AudioComponent = NewAudioComponent({ Send(SoundSubmix, 0.5f) });
			AudioComponent->Play();
			AudioComponent->SetSubmixSend(SoundSubmix, 0.1f);
			AudioComponent->Stop();

			TestTrue(TEXT("Sends"), IsSends(AudioComponent, { { SoundSubmix, 0.5f } }));
		});

		It(TEXT("leaves out submixes the user cannot see"), [this, NewAudioComponent, Send, IsSends]()
		{
			USoundSubmix* VisibleSubmix = NewObject<USoundSubmix>();
			USoundSubmix* HiddenSubmix = NewAsset<USoundSubmix, USoundSubmixFactory>(TEXT("Submix"));
			UAudioComponent* AudioComponent = NewAudioComponent({ Send(VisibleSubmix, 0.5f), Send(HiddenSubmix, 0.5f) });

			DenyAssetFolder([this, AudioComponent, VisibleSubmix, IsSends]()
			{
				TestTrue(TEXT("Only the visible submix"), IsSends(AudioComponent, { { VisibleSubmix, 0.5f } }));
			});
		});

		It(TEXT("rejects a null component"), [this]()
		{
			ExpectRaise([this]() { Subsystem->GetAudioComponentSubmixSends(nullptr); },
				TEXT("GetAudioComponentSubmixSends: AudioComponent must not be None"));
		});

		It(TEXT("rejects a component in a world that does not play audio"), [this, NewAudioComponent]()
		{
			UAudioComponent* AudioComponent = NewAudioComponent({});
			const bool bAllowedAudioPlayback = World->bAllowAudioPlayback;
			World->bAllowAudioPlayback = false;
			ON_SCOPE_EXIT
			{
				World->bAllowAudioPlayback = bAllowedAudioPlayback;
			};

			ExpectRaise([this, AudioComponent]() { Subsystem->GetAudioComponentSubmixSends(AudioComponent); }, TEXT("does not play audio"));
		});
	});

	// Global overrides outlive the test on the editor's audio device, so each test puts back what it changes.
	Describe(TEXT("GetGlobalPitchModulation"), [this]()
	{
		It(TEXT("reports a pitch set without a fade straight away"), [this]()
		{
			const float PreviousPitch = AudioDevice->GetGlobalPitchScale().GetTargetValue();
			ON_SCOPE_EXIT
			{
				UGameplayStatics::SetGlobalPitchModulation(World, PreviousPitch, 0.0f);
			};
			UGameplayStatics::SetGlobalPitchModulation(World, 0.5f, 0.0f);

			FAudioFadingScale PitchModulation;
			const FString Raised = CaptureErrors([this, &PitchModulation]() { PitchModulation = Subsystem->GetGlobalPitchModulation(World); });
			TestEqual(TEXT("Raised error"), Raised, FString());
			TestEqual(TEXT("Value"), PitchModulation.Value, 0.5f);
			TestEqual(TEXT("Target value"), PitchModulation.TargetValue, 0.5f);
		});

		It(TEXT("reports where a fade ends before the device updates"), [this]()
		{
			const float PreviousPitch = AudioDevice->GetGlobalPitchScale().GetTargetValue();
			ON_SCOPE_EXIT
			{
				UGameplayStatics::SetGlobalPitchModulation(World, PreviousPitch, 0.0f);
			};
			UGameplayStatics::SetGlobalPitchModulation(World, 1.0f, 0.0f);
			UGameplayStatics::SetGlobalPitchModulation(World, 0.5f, 10.0f);

			FAudioFadingScale PitchModulation;
			const FString Raised = CaptureErrors([this, &PitchModulation]() { PitchModulation = Subsystem->GetGlobalPitchModulation(World); });
			TestEqual(TEXT("Raised error"), Raised, FString());
			TestEqual(TEXT("Value"), PitchModulation.Value, 1.0f);
			TestEqual(TEXT("Target value"), PitchModulation.TargetValue, 0.5f);
		});

		It(TEXT("rejects a null world context"), [this]()
		{
			ExpectRaise([this]() { Subsystem->GetGlobalPitchModulation(nullptr); }, TEXT("GetGlobalPitchModulation: WorldContextObject must not be None"));
		});

		It(TEXT("rejects a world that does not play audio"), [this]()
		{
			const bool bAllowedAudioPlayback = World->bAllowAudioPlayback;
			World->bAllowAudioPlayback = false;
			ON_SCOPE_EXIT
			{
				World->bAllowAudioPlayback = bAllowedAudioPlayback;
			};

			ExpectRaise([this]() { Subsystem->GetGlobalPitchModulation(World); }, TEXT("does not play audio"));
		});
	});

	Describe(TEXT("GetSoundClassDistanceScale"), [this]()
	{
		It(TEXT("reports the authored distance scale until one is set"), [this]()
		{
			// Authored before registering: re-registering doesn't refresh a registered class's dynamic properties
			USoundClass* SoundClass = NewObject<USoundClass>();
			TransientClasses.Emplace(SoundClass);
			SoundClass->Properties.AttenuationDistanceScale = 2.0f;
			FPropertyChangedEvent ChangedEvent(FindFProperty<FProperty>(USoundClass::StaticClass(), GET_MEMBER_NAME_CHECKED(USoundClass, Properties)));
			static_cast<UObject*>(SoundClass)->PostEditChangeProperty(ChangedEvent);

			FAudioFadingScale DistanceScale;
			const FString Raised = CaptureErrors([this, SoundClass, &DistanceScale]() { DistanceScale = Subsystem->GetSoundClassDistanceScale(World, SoundClass); });
			TestEqual(TEXT("Raised error"), Raised, FString());
			TestEqual(TEXT("Value"), DistanceScale.Value, 2.0f);
			TestEqual(TEXT("Target value"), DistanceScale.TargetValue, 2.0f);
		});

		It(TEXT("reports a scale set through GameplayStatics"), [this]()
		{
			USoundClass* SoundClass = NewRegisteredSoundClass(1.0f);
			UGameplayStatics::SetSoundClassDistanceScale(World, SoundClass, 3.0f, 0.0f);

			FAudioFadingScale DistanceScale;
			const FString Raised = CaptureErrors([this, SoundClass, &DistanceScale]() { DistanceScale = Subsystem->GetSoundClassDistanceScale(World, SoundClass); });
			TestEqual(TEXT("Raised error"), Raised, FString());
			TestEqual(TEXT("Value"), DistanceScale.Value, 3.0f);
			TestEqual(TEXT("Target value"), DistanceScale.TargetValue, 3.0f);
		});

		It(TEXT("reports where a fade ends before the device updates"), [this]()
		{
			USoundClass* SoundClass = NewRegisteredSoundClass(1.0f);
			UGameplayStatics::SetSoundClassDistanceScale(World, SoundClass, 3.0f, 10.0f);

			FAudioFadingScale DistanceScale;
			const FString Raised = CaptureErrors([this, SoundClass, &DistanceScale]() { DistanceScale = Subsystem->GetSoundClassDistanceScale(World, SoundClass); });
			TestEqual(TEXT("Raised error"), Raised, FString());
			TestEqual(TEXT("Value"), DistanceScale.Value, 1.0f);
			TestEqual(TEXT("Target value"), DistanceScale.TargetValue, 3.0f);
		});

		It(TEXT("rejects a null sound class"), [this]()
		{
			ExpectRaise([this]() { Subsystem->GetSoundClassDistanceScale(World, nullptr); }, TEXT("GetSoundClassDistanceScale: SoundClass must not be None"));
		});

		It(TEXT("rejects a sound class the audio device has not registered"), [this]()
		{
			USoundClass* SoundClass = NewObject<USoundClass>();
			ExpectRaise([this, SoundClass]() { Subsystem->GetSoundClassDistanceScale(World, SoundClass); }, TEXT("the audio device doesn't know"));
		});

		It(TEXT("rejects a sound class the user cannot see"), [this]()
		{
			USoundClass* SoundClass = NewAsset<USoundClass, USoundClassFactory>(TEXT("SC"));

			DenyAssetFolder([this, SoundClass]()
			{
				ExpectRaise([this, SoundClass]() { Subsystem->GetSoundClassDistanceScale(World, SoundClass); }, TEXT("is not accessible"));
			});
		});

		It(TEXT("rejects a null world context"), [this]()
		{
			USoundClass* SoundClass = NewRegisteredSoundClass(1.0f);
			ExpectRaise([this, SoundClass]() { Subsystem->GetSoundClassDistanceScale(nullptr, SoundClass); }, TEXT("GetSoundClassDistanceScale: WorldContextObject must not be None"));
		});
	});

	Describe(TEXT("GetGlobalListenerFocusParameters"), [this]()
	{
		It(TEXT("reports the scales GameplayStatics set, clamped to zero or more"), [this]()
		{
			const FGlobalFocusSettings PreviousFocusSettings = AudioDevice->GetGlobalFocusSettings();
			ON_SCOPE_EXIT
			{
				AudioDevice->SetGlobalFocusSettings(PreviousFocusSettings);
			};
			UGameplayStatics::SetGlobalListenerFocusParameters(World, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, -1.0f);

			FAudioListenerFocusScales FocusScales;
			const FString Raised = CaptureErrors([this, &FocusScales]() { FocusScales = Subsystem->GetGlobalListenerFocusParameters(World); });
			TestEqual(TEXT("Raised error"), Raised, FString());
			TestEqual(TEXT("Focus azimuth scale"), FocusScales.FocusAzimuthScale, 0.1f);
			TestEqual(TEXT("Non-focus azimuth scale"), FocusScales.NonFocusAzimuthScale, 0.2f);
			TestEqual(TEXT("Focus distance scale"), FocusScales.FocusDistanceScale, 0.3f);
			TestEqual(TEXT("Non-focus distance scale"), FocusScales.NonFocusDistanceScale, 0.4f);
			TestEqual(TEXT("Focus volume scale"), FocusScales.FocusVolumeScale, 0.5f);
			TestEqual(TEXT("Non-focus volume scale"), FocusScales.NonFocusVolumeScale, 0.6f);
			TestEqual(TEXT("Focus priority scale"), FocusScales.FocusPriorityScale, 0.7f);
			TestEqual(TEXT("Non-focus priority scale"), FocusScales.NonFocusPriorityScale, 0.0f);
		});

		It(TEXT("rejects a null world context"), [this]()
		{
			ExpectRaise([this]() { Subsystem->GetGlobalListenerFocusParameters(nullptr); }, TEXT("GetGlobalListenerFocusParameters: WorldContextObject must not be None"));
		});

		It(TEXT("rejects a world that does not play audio"), [this]()
		{
			const bool bAllowedAudioPlayback = World->bAllowAudioPlayback;
			World->bAllowAudioPlayback = false;
			ON_SCOPE_EXIT
			{
				World->bAllowAudioPlayback = bAllowedAudioPlayback;
			};

			ExpectRaise([this]() { Subsystem->GetGlobalListenerFocusParameters(World); }, TEXT("does not play audio"));
		});
	});

	// The raise for running without the editor isn't tested: these tests only run in the editor.
	Describe(TEXT("RealTimeAudio"), [this]()
	{
		BeforeEach([this]()
		{
			bSavedRealTimeAudioMuted = GEditor->IsRealTimeAudioMuted();
			SavedRealTimeAudioVolume = GEditor->GetRealTimeAudioVolume();
		});

		AfterEach([this]()
		{
			GEditor->MuteRealTimeAudio(bSavedRealTimeAudioMuted);
			GEditor->SetRealTimeAudioVolume(SavedRealTimeAudioVolume);
		});

		It(TEXT("mutes and unmutes the editor's realtime audio"), [this]()
		{
			const FString Raised = CaptureErrors([this]()
			{
				Subsystem->SetRealTimeAudioMuted(true);
				TestTrue(TEXT("Muted after muting"), Subsystem->IsRealTimeAudioMuted());
				TestTrue(TEXT("Editor sees it muted"), GEditor->IsRealTimeAudioMuted());

				Subsystem->SetRealTimeAudioMuted(false);
				TestFalse(TEXT("Muted after unmuting"), Subsystem->IsRealTimeAudioMuted());
				TestFalse(TEXT("Editor sees it muted after unmuting"), GEditor->IsRealTimeAudioMuted());
			});
			TestEqual(TEXT("Raised error"), Raised, FString());
		});

		It(TEXT("sets the editor's realtime audio volume"), [this]()
		{
			const FString Raised = CaptureErrors([this]()
			{
				Subsystem->SetRealTimeAudioVolume(0.25f);
				TestEqual(TEXT("Volume"), Subsystem->GetRealTimeAudioVolume(), 0.25f);
				TestEqual(TEXT("Editor volume"), GEditor->GetRealTimeAudioVolume(), 0.25f);
			});
			TestEqual(TEXT("Raised error"), Raised, FString());
		});

		It(TEXT("leaves mute alone when the volume changes"), [this]()
		{
			const FString Raised = CaptureErrors([this]()
			{
				Subsystem->SetRealTimeAudioMuted(true);
				Subsystem->SetRealTimeAudioVolume(0.5f);
				TestTrue(TEXT("Still muted"), Subsystem->IsRealTimeAudioMuted());
				TestEqual(TEXT("Volume while muted"), Subsystem->GetRealTimeAudioVolume(), 0.5f);
			});
			TestEqual(TEXT("Raised error"), Raised, FString());
		});

		It(TEXT("accepts the ends of the volume range"), [this]()
		{
			const FString Raised = CaptureErrors([this]()
			{
				Subsystem->SetRealTimeAudioVolume(0.0f);
				TestEqual(TEXT("Volume at 0"), Subsystem->GetRealTimeAudioVolume(), 0.0f);
				Subsystem->SetRealTimeAudioVolume(1.0f);
				TestEqual(TEXT("Volume at 1"), Subsystem->GetRealTimeAudioVolume(), 1.0f);
			});
			TestEqual(TEXT("Raised error"), Raised, FString());
		});

		It(TEXT("rejects a volume outside 0 to 1 and keeps the old one"), [this]()
		{
			Subsystem->SetRealTimeAudioVolume(0.5f);

			const FString Expected(TEXT("SetRealTimeAudioVolume: Volume must be between 0 and 1"));
			const float Rejected[] = { -0.1f, 1.5f, TNumericLimits<float>::Max(), std::numeric_limits<float>::quiet_NaN() };
			AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, UE_ARRAY_COUNT(Rejected));
			for (const float Volume : Rejected)
			{
				const FString Raised = CaptureErrors([this, Volume]() { Subsystem->SetRealTimeAudioVolume(Volume); });
				TestTrue(FString::Printf(TEXT("%f raises '%s'"), Volume, *Raised), Raised.Contains(Expected));
			}
			TestEqual(TEXT("Volume kept"), GEditor->GetRealTimeAudioVolume(), 0.5f);
		});
	});

	Describe(TEXT("GetAudioComponentBusRouting"), [this]()
	{
		AfterEach([this]()
		{
			for (const TStrongObjectPtr<UAudioComponent>& AudioComponent : BusRoutingComponents)
			{
				if (AudioComponent)
				{
					AudioComponent->Stop();
					AudioComponent->DestroyComponent();
				}
			}
			BusRoutingComponents.Reset();
		});

		// A procedural wave plays silence for as long as a test needs, and its bus sends are the test's to set.
		const auto NewAudioComponent = [this](const TArray<FSoundSourceBusSendInfo>& PreEffectSends)
		{
			USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>();
			Wave->SetSampleRate(48000);
			Wave->NumChannels = 1;
			Wave->Duration = INDEFINITELY_LOOPING_DURATION;
			Wave->bLooping = true;
			Wave->bEnableBusSends = true;
			Wave->PreEffectBusSends = PreEffectSends;

			UAudioComponent* AudioComponent =
				UGameplayStatics::CreateSound2D(World, Wave, 1.0f, 1.0f, 0.0f, nullptr, false, false /* bAutoDestroy */);
			if (TestNotNull(TEXT("Audio component"), AudioComponent))
			{
				BusRoutingComponents.Emplace(AudioComponent);
			}
			return AudioComponent;
		};

		const auto Send = [](UAudioBus* AudioBus, float SendLevel)
		{
			FSoundSourceBusSendInfo SendInfo;
			SendInfo.AudioBus = AudioBus;
			SendInfo.SendLevel = SendLevel;
			return SendInfo;
		};

		const auto GetBusRouting = [this](const UAudioComponent* AudioComponent)
		{
			FAudioComponentBusRouting BusRouting;
			const FString Raised = CaptureErrors([this, AudioComponent, &BusRouting]()
			{
				BusRouting = Subsystem->GetAudioComponentBusRouting(AudioComponent);
			});
			TestEqual(TEXT("Raised error"), Raised, FString());
			return BusRouting;
		};

		// Matches each send by its bus, source bus or audio bus, and level.
		const auto AreSendsEqual = [](const TArray<FSoundSourceBusSendInfo>& Sends, const TArray<TPair<UObject*, float>>& Expected)
		{
			if (Sends.Num() != Expected.Num())
			{
				return false;
			}
			for (int32 Index = 0; Index < Expected.Num(); ++Index)
			{
				const UObject* Bus = Sends[Index].SoundSourceBus
					? static_cast<const UObject*>(Sends[Index].SoundSourceBus.Get())
					: static_cast<const UObject*>(Sends[Index].AudioBus.Get());
				if (Bus != Expected[Index].Key || Sends[Index].SendLevel != Expected[Index].Value)
				{
					return false;
				}
			}
			return true;
		};

		It(TEXT("merges the bus send setters into the sound's sends before it plays"), [this, NewAudioComponent, Send, GetBusRouting, AreSendsEqual]()
		{
			UAudioBus* SoundBus = NewObject<UAudioBus>();
			UAudioBus* AddedBus = NewObject<UAudioBus>();
			USoundSourceBus* SourceBus = NewObject<USoundSourceBus>();
			UAudioComponent* AudioComponent = NewAudioComponent({ Send(SoundBus, 0.5f) });
			if (!AudioComponent)
			{
				return;
			}
			AudioComponent->SetAudioBusSendPreEffect(SoundBus, 0.25f);
			AudioComponent->SetAudioBusSendPreEffect(AddedBus, 0.75f);
			AudioComponent->SetSourceBusSendPostEffect(SourceBus, 0.4f);
			AudioComponent->SetAudioBusSendPostAttenuation(AddedBus, 0.6f);

			const FAudioComponentBusRouting BusRouting = GetBusRouting(AudioComponent);
			TestTrue(TEXT("Pre-effect sends"), AreSendsEqual(BusRouting.PreEffectBusSends, { { SoundBus, 0.25f }, { AddedBus, 0.75f } }));
			TestTrue(TEXT("Post-effect sends"), AreSendsEqual(BusRouting.PostEffectBusSends, { { SourceBus, 0.4f } }));
			TestTrue(TEXT("Post-attenuation sends"), AreSendsEqual(BusRouting.PostAttenuationBusSends, { { AddedBus, 0.6f } }));
			TestFalse(TEXT("Output to bus only overridden"), BusRouting.bOutputToBusOnlyOverridden);
		});

		It(TEXT("reads the playing sound's sends, including ones set before and after play"), [this, NewAudioComponent, Send, GetBusRouting, AreSendsEqual]()
		{
			UAudioBus* SoundBus = NewObject<UAudioBus>();
			UAudioBus* AddedBus = NewObject<UAudioBus>();
			UAudioComponent* AudioComponent = NewAudioComponent({ Send(SoundBus, 0.5f) });
			if (!AudioComponent)
			{
				return;
			}
			AudioComponent->SetAudioBusSendPreEffect(AddedBus, 0.75f);
			AudioComponent->Play();
			AudioComponent->SetAudioBusSendPreEffect(SoundBus, 0.1f);

			TestTrue(TEXT("Playing"), AudioComponent->IsPlaying());
			TestTrue(TEXT("Pre-effect sends"), AreSendsEqual(GetBusRouting(AudioComponent).PreEffectBusSends, { { SoundBus, 0.1f }, { AddedBus, 0.75f } }));
		});

		It(TEXT("keeps set_output_to_bus_only from before play and hands it to the sound"), [this, NewAudioComponent, GetBusRouting]()
		{
			UAudioComponent* AudioComponent = NewAudioComponent({});
			if (!AudioComponent)
			{
				return;
			}
			AudioComponent->SetOutputToBusOnly(true);

			const FAudioComponentBusRouting Pending = GetBusRouting(AudioComponent);
			TestTrue(TEXT("Pending override"), Pending.bOutputToBusOnlyOverridden);
			TestTrue(TEXT("Pending output to bus only"), Pending.bOutputToBusOnly);

			AudioComponent->Play();
			const FAudioComponentBusRouting Playing = GetBusRouting(AudioComponent);
			TestTrue(TEXT("Playing override"), Playing.bOutputToBusOnlyOverridden);
			TestTrue(TEXT("Playing output to bus only"), Playing.bOutputToBusOnly);
			TestFalse(TEXT("Nothing left pending"), AudioComponent->GetPendingOutputToBusOnly().IsSet());

			AudioComponent->SetOutputToBusOnly(false);
			const FAudioComponentBusRouting Cleared = GetBusRouting(AudioComponent);
			TestTrue(TEXT("Still overridden"), Cleared.bOutputToBusOnlyOverridden);
			TestFalse(TEXT("Output to bus only after clearing"), Cleared.bOutputToBusOnly);
			TestTrue(TEXT("Bus sends still forced on"), Cleared.bBusSendsForcedOn);
		});

		It(TEXT("keeps a true then false from before play the way playing would"), [this, NewAudioComponent, GetBusRouting]()
		{
			UAudioComponent* AudioComponent = NewAudioComponent({});
			if (!AudioComponent)
			{
				return;
			}
			AudioComponent->SetOutputToBusOnly(true);
			AudioComponent->SetOutputToBusOnly(false);

			const FAudioComponentBusRouting Pending = GetBusRouting(AudioComponent);
			TestFalse(TEXT("Pending output to bus only"), Pending.bOutputToBusOnly);
			TestTrue(TEXT("Pending bus sends forced on"), Pending.bBusSendsForcedOn);

			AudioComponent->Play();
			const FAudioComponentBusRouting Playing = GetBusRouting(AudioComponent);
			TestTrue(TEXT("Playing override"), Playing.bOutputToBusOnlyOverridden);
			TestFalse(TEXT("Playing output to bus only"), Playing.bOutputToBusOnly);
			TestTrue(TEXT("Playing bus sends forced on"), Playing.bBusSendsForcedOn);
		});

		It(TEXT("falls back to the sound's own sends once stopped"), [this, NewAudioComponent, Send, GetBusRouting, AreSendsEqual]()
		{
			UAudioBus* SoundBus = NewObject<UAudioBus>();
			UAudioComponent* AudioComponent = NewAudioComponent({ Send(SoundBus, 0.5f) });
			if (!AudioComponent)
			{
				return;
			}
			AudioComponent->SetOutputToBusOnly(true);
			AudioComponent->Play();
			AudioComponent->SetAudioBusSendPreEffect(SoundBus, 0.1f);
			AudioComponent->Stop();

			const FAudioComponentBusRouting BusRouting = GetBusRouting(AudioComponent);
			TestTrue(TEXT("Pre-effect sends"), AreSendsEqual(BusRouting.PreEffectBusSends, { { SoundBus, 0.5f } }));
			TestFalse(TEXT("Output to bus only overridden"), BusRouting.bOutputToBusOnlyOverridden);
		});

		It(TEXT("leaves out buses the user cannot see"), [this, NewAudioComponent, Send, GetBusRouting, AreSendsEqual]()
		{
			UAudioBus* VisibleBus = NewObject<UAudioBus>();
			UAudioBus* HiddenBus = NewAsset<UAudioBus, UAudioBusFactory>(TEXT("Bus"));
			UAudioComponent* AudioComponent = NewAudioComponent({ Send(VisibleBus, 0.5f), Send(HiddenBus, 0.5f) });
			if (!AudioComponent)
			{
				return;
			}

			DenyAssetFolder([this, AudioComponent, VisibleBus, GetBusRouting, AreSendsEqual]()
			{
				TestTrue(TEXT("Only the visible bus"), AreSendsEqual(GetBusRouting(AudioComponent).PreEffectBusSends, { { VisibleBus, 0.5f } }));
			});
		});

		It(TEXT("rejects a null component"), [this]()
		{
			ExpectRaise([this]() { Subsystem->GetAudioComponentBusRouting(nullptr); },
				TEXT("GetAudioComponentBusRouting: AudioComponent must not be None"));
		});

		It(TEXT("rejects a component in a world that does not play audio"), [this, NewAudioComponent]()
		{
			UAudioComponent* AudioComponent = NewAudioComponent({});
			if (!AudioComponent)
			{
				return;
			}
			const bool bAllowedAudioPlayback = World->bAllowAudioPlayback;
			World->bAllowAudioPlayback = false;
			ON_SCOPE_EXIT
			{
				World->bAllowAudioPlayback = bAllowedAudioPlayback;
			};

			ExpectRaise([this, AudioComponent]() { Subsystem->GetAudioComponentBusRouting(AudioComponent); }, TEXT("does not play audio"));
		});
	});

	// Analysis has to stop before AfterEach unregisters the submix, or the device keeps a pointer to it.
	Describe(TEXT("GetSubmixAnalysisState"), [this]()
	{
		It(TEXT("reports nothing running on a submix that hasn't started"), [this]()
		{
			const FAudioSubmixAnalysisState AnalysisState = GetSubmixAnalysisState(NewRegisteredSubmix({}));
			TestFalse(TEXT("Envelope following"), AnalysisState.bIsEnvelopeFollowing);
			TestFalse(TEXT("Spectrum analysing"), AnalysisState.bIsSpectrumAnalyzing);
		});

		It(TEXT("reports spectrum analysis and its settings until it stops"), [this]()
		{
			USoundSubmix* Submix = NewRegisteredSubmix({});
			Submix->StartSpectralAnalysis(AudioDevice, EFFTSize::Large, EFFTPeakInterpolationMethod::Quadratic, EFFTWindowType::Blackman, 0.25f, EAudioSpectrumType::PowerSpectrum);
			ON_SCOPE_EXIT
			{
				Submix->StopSpectralAnalysis(AudioDevice);
			};

			const FAudioSubmixAnalysisState AnalysisState = GetSubmixAnalysisState(Submix);
			TestTrue(TEXT("Spectrum analysing"), AnalysisState.bIsSpectrumAnalyzing);
			TestFalse(TEXT("Envelope following"), AnalysisState.bIsEnvelopeFollowing);
			TestEqual(TEXT("FFT size"), AnalysisState.FFTSize, EFFTSize::Large);
			TestEqual(TEXT("Interpolation"), AnalysisState.InterpolationMethod, EFFTPeakInterpolationMethod::Quadratic);
			TestEqual(TEXT("Window"), AnalysisState.WindowType, EFFTWindowType::Blackman);
			TestEqual(TEXT("Hop size"), AnalysisState.HopSize, 0.25f);
			TestEqual(TEXT("Spectrum type"), AnalysisState.SpectrumType, EAudioSpectrumType::PowerSpectrum);

			Submix->StopSpectralAnalysis(AudioDevice);
			TestFalse(TEXT("Spectrum analysing after stopping"), GetSubmixAnalysisState(Submix).bIsSpectrumAnalyzing);
		});

		It(TEXT("reports envelope following until it stops"), [this]()
		{
			USoundSubmix* Submix = NewRegisteredSubmix({});
			Submix->StartEnvelopeFollowing(AudioDevice);
			ON_SCOPE_EXIT
			{
				Submix->StopEnvelopeFollowing(AudioDevice);
			};

			const FAudioSubmixAnalysisState AnalysisState = GetSubmixAnalysisState(Submix);
			TestTrue(TEXT("Envelope following"), AnalysisState.bIsEnvelopeFollowing);
			TestFalse(TEXT("Spectrum analysing"), AnalysisState.bIsSpectrumAnalyzing);

			Submix->StopEnvelopeFollowing(AudioDevice);
			TestFalse(TEXT("Envelope following after stopping"), GetSubmixAnalysisState(Submix).bIsEnvelopeFollowing);
		});

		It(TEXT("keeps reporting envelope following until every start is stopped"), [this]()
		{
			USoundSubmix* Submix = NewRegisteredSubmix({});
			Submix->StartEnvelopeFollowing(AudioDevice);
			Submix->StartEnvelopeFollowing(AudioDevice);
			ON_SCOPE_EXIT
			{
				Submix->StopEnvelopeFollowing(AudioDevice);
				Submix->StopEnvelopeFollowing(AudioDevice);
			};

			Submix->StopEnvelopeFollowing(AudioDevice);
			TestTrue(TEXT("Envelope following after one of two stops"), GetSubmixAnalysisState(Submix).bIsEnvelopeFollowing);
			Submix->StopEnvelopeFollowing(AudioDevice);
			TestFalse(TEXT("Envelope following after both stops"), GetSubmixAnalysisState(Submix).bIsEnvelopeFollowing);
		});

		It(TEXT("rejects a null submix"), [this]()
		{
			ExpectRaise([this]() { Subsystem->GetSubmixAnalysisState(World, nullptr); }, TEXT("GetSubmixAnalysisState: Submix must not be None"));
		});

		It(TEXT("rejects a submix the audio device has not registered"), [this]()
		{
			USoundSubmix* Submix = NewObject<USoundSubmix>();
			ExpectRaise([this, Submix]() { Subsystem->GetSubmixAnalysisState(World, Submix); }, TEXT("the audio device doesn't know"));
		});

		It(TEXT("rejects a submix the user cannot see"), [this]()
		{
			USoundSubmix* Submix = RegisterSubmix(NewAsset<USoundSubmix, USoundSubmixFactory>(TEXT("Submix")));

			DenyAssetFolder([this, Submix]()
			{
				ExpectRaise([this, Submix]() { Subsystem->GetSubmixAnalysisState(World, Submix); }, TEXT("is not accessible"));
			});
		});

		It(TEXT("rejects a world that does not play audio"), [this]()
		{
			USoundSubmix* Submix = NewRegisteredSubmix({});
			const bool bAllowedAudioPlayback = World->bAllowAudioPlayback;
			World->bAllowAudioPlayback = false;
			ON_SCOPE_EXIT
			{
				World->bAllowAudioPlayback = bAllowedAudioPlayback;
			};

			ExpectRaise([this, Submix]() { Subsystem->GetSubmixAnalysisState(World, Submix); }, TEXT("does not play audio"));
		});
	});

	Describe(TEXT("GetSubmixLevels"), [this]()
	{
		It(TEXT("reports full levels for a submix that was never set"), [this]()
		{
			USoundSubmix* Submix = NewRegisteredSubmix({});

			FAudioSubmixLevels SubmixLevels;
			const FString Raised = CaptureErrors([this, Submix, &SubmixLevels]() { SubmixLevels = Subsystem->GetSubmixLevels(World, Submix); });
			TestEqual(TEXT("Raised error"), Raised, FString());
			TestEqual(TEXT("Output volume"), SubmixLevels.OutputVolume, 1.0f);
			TestEqual(TEXT("Wet level"), SubmixLevels.WetLevel, 1.0f);
			TestEqual(TEXT("Dry level"), SubmixLevels.DryLevel, 1.0f);
		});

		It(TEXT("reports the levels the submix's setters requested"), [this]()
		{
			USoundSubmix* Submix = NewRegisteredSubmix({});
			Submix->SetSubmixOutputVolume(World, 0.25f);
			Submix->SetSubmixWetLevel(World, 0.5f);
			Submix->SetSubmixDryLevel(World, 0.75f);

			FAudioSubmixLevels SubmixLevels;
			const FString Raised = CaptureErrors([this, Submix, &SubmixLevels]() { SubmixLevels = Subsystem->GetSubmixLevels(World, Submix); });
			TestEqual(TEXT("Raised error"), Raised, FString());
			TestEqual(TEXT("Output volume"), SubmixLevels.OutputVolume, 0.25f);
			TestEqual(TEXT("Wet level"), SubmixLevels.WetLevel, 0.5f);
			TestEqual(TEXT("Dry level"), SubmixLevels.DryLevel, 0.75f);
		});

		It(TEXT("reports each level clamped between 0 and 1"), [this]()
		{
			USoundSubmix* Submix = NewRegisteredSubmix({});
			Submix->SetSubmixOutputVolume(World, 2.0f);
			Submix->SetSubmixWetLevel(World, -1.0f);
			Submix->SetSubmixDryLevel(World, 0.5f);

			FAudioSubmixLevels SubmixLevels;
			const FString Raised = CaptureErrors([this, Submix, &SubmixLevels]() { SubmixLevels = Subsystem->GetSubmixLevels(World, Submix); });
			TestEqual(TEXT("Raised error"), Raised, FString());
			TestEqual(TEXT("Output volume"), SubmixLevels.OutputVolume, 1.0f);
			TestEqual(TEXT("Wet level"), SubmixLevels.WetLevel, 0.0f);
			TestEqual(TEXT("Dry level"), SubmixLevels.DryLevel, 0.5f);
		});

		It(TEXT("reports full levels again once the submix is registered again"), [this]()
		{
			USoundSubmix* Submix = NewRegisteredSubmix({});
			Submix->SetSubmixOutputVolume(World, 0.25f);
			FAudioDeviceManager* AudioDeviceManager = GEngine->GetAudioDeviceManager();
			AudioDeviceManager->UnregisterSoundSubmix(Submix);
			AudioDeviceManager->RegisterSoundSubmix(Submix);

			FAudioSubmixLevels SubmixLevels;
			const FString Raised = CaptureErrors([this, Submix, &SubmixLevels]() { SubmixLevels = Subsystem->GetSubmixLevels(World, Submix); });
			TestEqual(TEXT("Raised error"), Raised, FString());
			TestEqual(TEXT("Output volume"), SubmixLevels.OutputVolume, 1.0f);
		});

		It(TEXT("doesn't see levels set straight through the audio device"), [this]()
		{
			USoundSubmix* Submix = NewRegisteredSubmix({});
			AudioDevice->SetSubmixWetDryLevel(Submix, 0.25f, 0.5f, 0.75f);

			FAudioSubmixLevels SubmixLevels;
			const FString Raised = CaptureErrors([this, Submix, &SubmixLevels]() { SubmixLevels = Subsystem->GetSubmixLevels(World, Submix); });
			TestEqual(TEXT("Raised error"), Raised, FString());
			TestEqual(TEXT("Output volume"), SubmixLevels.OutputVolume, 1.0f);
			TestEqual(TEXT("Wet level"), SubmixLevels.WetLevel, 1.0f);
			TestEqual(TEXT("Dry level"), SubmixLevels.DryLevel, 1.0f);
		});

		It(TEXT("rejects a null submix"), [this]()
		{
			ExpectRaise([this]() { Subsystem->GetSubmixLevels(World, nullptr); }, TEXT("GetSubmixLevels: Submix must not be None"));
		});

		It(TEXT("rejects a submix the audio device has not registered"), [this]()
		{
			USoundSubmix* Submix = NewObject<USoundSubmix>();
			ExpectRaise([this, Submix]() { Subsystem->GetSubmixLevels(World, Submix); }, TEXT("the audio device doesn't know"));
		});

		It(TEXT("rejects a submix the user cannot see"), [this]()
		{
			USoundSubmix* Submix = RegisterSubmix(NewAsset<USoundSubmix, USoundSubmixFactory>(TEXT("Submix")));

			DenyAssetFolder([this, Submix]()
			{
				ExpectRaise([this, Submix]() { Subsystem->GetSubmixLevels(World, Submix); }, TEXT("is not accessible"));
			});
		});

		It(TEXT("rejects a null world context"), [this]()
		{
			USoundSubmix* Submix = NewRegisteredSubmix({});
			ExpectRaise([this, Submix]() { Subsystem->GetSubmixLevels(nullptr, Submix); }, TEXT("GetSubmixLevels: WorldContextObject must not be None"));
		});

		It(TEXT("rejects a world that does not play audio"), [this]()
		{
			USoundSubmix* Submix = NewRegisteredSubmix({});
			const bool bAllowedAudioPlayback = World->bAllowAudioPlayback;
			World->bAllowAudioPlayback = false;
			ON_SCOPE_EXIT
			{
				World->bAllowAudioPlayback = bAllowedAudioPlayback;
			};

			ExpectRaise([this, Submix]() { Subsystem->GetSubmixLevels(World, Submix); }, TEXT("does not play audio"));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
