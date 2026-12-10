// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioRuntimeStateSubsystem.h"

#include "ActiveSound.h"
#include "Audio.h"
#include "Audio/AudioDebug.h"
#include "AudioBusSubsystem.h"
#include "AudioDevice.h"
#include "AudioDeviceManager.h"
#include "AudioEditorScriptingUtils.h"
#include "AudioEffect.h"
#include "AudioMixerDevice.h"
#include "AudioMixerSubmix.h"
#include "Components/AudioComponent.h"
#include "CoreGlobals.h"
#include "Curves/CurveFloat.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Math/UnrealMathUtility.h"
#include "Sound/AudioBus.h"
#include "Sound/AudioVolume.h"
#include "Sound/ReverbEffect.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundCue.h"
#include "Sound/SoundEffectSubmix.h"
#include "Sound/SoundMix.h"
#include "Sound/SoundSourceBus.h"
#include "Sound/SoundSubmix.h"
#include "Sound/SoundWave.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AudioRuntimeStateSubsystem)

namespace UE::Audio::AudioRuntimeStateSubsystem::Private
{
	// Mix and class state belong to the audio thread. The editor has none, so the game thread can read them; fencing a running
	// audio thread instead risks deadlocks during teardown.
	FAudioDevice* FindAudioDevice(const TCHAR* FunctionName, const UObject* WorldContextObject)
	{
		using namespace UE::Audio::EditorScripting;

		if (IsAudioThreadRunning())
		{
			RaiseError(FunctionName, TEXT("only works in the editor, where audio runs on the game thread"));
			return nullptr;
		}

		if (!WorldContextObject)
		{
			RaiseError(FunctionName, TEXT("WorldContextObject must not be None"));
			return nullptr;
		}

		UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
		if (!World)
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' is not in a world"), *ToDisplayPath(WorldContextObject)));
			return nullptr;
		}

		// Same conditions under which GameplayStatics.push_sound_mix_modifier does nothing.
		FAudioDevice* AudioDevice = (GEngine->UseSound() && World->bAllowAudioPlayback) ? World->GetAudioDeviceRaw() : nullptr;
		if (!AudioDevice)
		{
			RaiseError(FunctionName, FString::Printf(TEXT("world '%s' does not play audio"), *World->GetName()));
		}
		return AudioDevice;
	}

	// FSoundClassProperties' constructor isn't exported, so failures return the class defaults instead.
	const FSoundClassProperties& GetDefaultProperties()
	{
		return GetDefault<USoundClass>()->Properties;
	}

#if ENABLE_AUDIO_DEBUG
	// Solo and mute state is global rather than per device, and its game-thread copy is safe to use with or without an audio thread.
	::Audio::FAudioDebugger* FindDebugger(const TCHAR* FunctionName)
	{
		FAudioDeviceManager* DeviceManager = GEngine ? GEngine->GetAudioDeviceManager() : nullptr;
		if (!DeviceManager)
		{
			UE::Audio::EditorScripting::RaiseError(FunctionName, TEXT("audio is disabled"));
			return nullptr;
		}
		return &DeviceManager->GetDebugger();
	}

	::Audio::FAudioDebugger* FindDebugger(const TCHAR* FunctionName, const UObject* Asset, const TCHAR* ParamName)
	{
		using namespace UE::Audio::EditorScripting;

		if (!Asset)
		{
			RaiseError(FunctionName, FString::Printf(TEXT("%s must not be None"), ParamName));
			return nullptr;
		}

		if (!CheckCanReadAsset(FunctionName, Asset))
		{
			return nullptr;
		}

		return FindDebugger(FunctionName);
	}

	void SetSoloOrMute(
		const TCHAR* FunctionName,
		const UObject* Asset,
		const TCHAR* ParamName,
		void (::Audio::FAudioDebugger::*Setter)(FName, bool),
		bool bOn)
	{
		if (::Audio::FAudioDebugger* Debugger = FindDebugger(FunctionName, Asset, ParamName))
		{
			(Debugger->*Setter)(Asset->GetFName(), bOn);
		}
	}

	bool IsExplicitlySoloedOrMuted(
		const TCHAR* FunctionName,
		const UObject* Asset,
		const TCHAR* ParamName,
		bool (::Audio::FAudioDebugger::*Getter)(FName) const)
	{
		const ::Audio::FAudioDebugger* Debugger = FindDebugger(FunctionName, Asset, ParamName);
		return Debugger && (Debugger->*Getter)(Asset->GetFName());
	}
#else
	void RaiseCompiledOut(const TCHAR* FunctionName)
	{
		UE::Audio::EditorScripting::RaiseError(FunctionName, TEXT("audio debugging is compiled out of this build"));
	}
#endif // ENABLE_AUDIO_DEBUG

	UEditorEngine* FindEditor(const TCHAR* FunctionName)
	{
		if (!GEditor)
		{
			UE::Audio::EditorScripting::RaiseError(FunctionName, TEXT("needs the editor"));
		}
		return GEditor;
	}
}

namespace UE::Audio::AudioRuntimeStateSubsystem::Private
{
	// UEFN hides engine and game content, so don't name assets the user couldn't open.
	void HideUnreadableAssets(FReverbSettings& ReverbSettings)
	{
		using namespace UE::Audio::EditorScripting;

		if (ReverbSettings.ReverbEffect && !CanReadAsset(ReverbSettings.ReverbEffect))
		{
			ReverbSettings.ReverbEffect = nullptr;
		}
		if (ReverbSettings.ReverbPluginEffect && !CanReadAsset(ReverbSettings.ReverbPluginEffect))
		{
			ReverbSettings.ReverbPluginEffect = nullptr;
		}
	}
}

TArray<FAudioActivatedReverb> UAudioRuntimeStateSubsystem::GetActivatedReverbEffects(const UObject* WorldContextObject) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;

	TArray<FAudioActivatedReverb> ActivatedReverbs;

	FAudioDevice* AudioDevice = FindAudioDevice(TEXT("GetActivatedReverbEffects"), WorldContextObject);
	if (!AudioDevice)
	{
		return ActivatedReverbs;
	}

	for (const TPair<FName, FActivatedReverb>& Pair : AudioDevice->GetActiveReverb())
	{
		FAudioActivatedReverb& ActivatedReverb = ActivatedReverbs.AddDefaulted_GetRef();
		ActivatedReverb.Tag = Pair.Key;
		ActivatedReverb.Priority = Pair.Value.Priority;
		ActivatedReverb.ReverbSettings = Pair.Value.ReverbSettings;
		HideUnreadableAssets(ActivatedReverb.ReverbSettings);
	}

	// Stable, so equal priorities keep the device's order and the first is the one it applies.
	ActivatedReverbs.StableSort([](const FAudioActivatedReverb& A, const FAudioActivatedReverb& B)
	{
		return A.Priority > B.Priority;
	});

	return ActivatedReverbs;
}

FAudioVolumeReverb UAudioRuntimeStateSubsystem::GetListenerAudioVolumeReverb(const UObject* WorldContextObject) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;
	using namespace UE::Audio::EditorScripting;

	FAudioVolumeReverb VolumeReverb;

	const TCHAR* FunctionName = TEXT("GetListenerAudioVolumeReverb");
	FAudioDevice* AudioDevice = FindAudioDevice(FunctionName, WorldContextObject);
	if (!AudioDevice)
	{
		return VolumeReverb;
	}

	// Same choice as au.Debug.SoundReverb: the highest priority volume across the world's listeners.
	UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
	bool bFoundListener = false;
	for (const FListenerProxy& Listener : AudioDevice->ListenerProxies)
	{
		if (Listener.WorldID != World->GetUniqueID())
		{
			continue;
		}

		FReverbSettings ReverbSettings;
		AAudioVolume* AudioVolume = World->GetAudioSettings(Listener.Transform.GetLocation(), &ReverbSettings, nullptr);
		if (!bFoundListener || (AudioVolume && (!VolumeReverb.AudioVolume || AudioVolume->GetPriority() > VolumeReverb.Priority)))
		{
			VolumeReverb.AudioVolume = AudioVolume;
			VolumeReverb.Priority = AudioVolume ? AudioVolume->GetPriority() : 0.0f;
			VolumeReverb.ReverbSettings = ReverbSettings;
		}
		bFoundListener = true;
	}

	if (!bFoundListener)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("world '%s' has no listener"), *World->GetName()));
		return VolumeReverb;
	}

	HideUnreadableAssets(VolumeReverb.ReverbSettings);
	return VolumeReverb;
}

TArray<FAudioActiveSoundMix> UAudioRuntimeStateSubsystem::GetActiveSoundMixes(const UObject* WorldContextObject) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;

	TArray<FAudioActiveSoundMix> ActiveSoundMixes;

	FAudioDevice* AudioDevice = FindAudioDevice(TEXT("GetActiveSoundMixes"), WorldContextObject);
	if (!AudioDevice)
	{
		return ActiveSoundMixes;
	}

	// The effects manager only picks its EQ mix from these, so it's always one of them.
	const FAudioEffectsManager* Effects = AudioDevice->GetEffects();
	const USoundMix* EQSoundMix = Effects ? Effects->GetCurrentEQMix() : nullptr;

	for (const TPair<USoundMix*, FSoundMixState>& Pair : AudioDevice->GetSoundMixModifiers())
	{
		FAudioActiveSoundMix& ActiveSoundMix = ActiveSoundMixes.AddDefaulted_GetRef();
		ActiveSoundMix.SoundMix = Pair.Key;
		ActiveSoundMix.bIsBaseSoundMix = Pair.Value.IsBaseSoundMix;
		ActiveSoundMix.PushCount = static_cast<int32>(Pair.Value.ActiveRefCount);
		ActiveSoundMix.PassivePushCount = static_cast<int32>(Pair.Value.PassiveRefCount);
		ActiveSoundMix.FadeAmount = Pair.Value.InterpValue;
		ActiveSoundMix.bIsCurrentEQMix = (Pair.Key == EQSoundMix);
	}

	// UEFN hides engine and game content, so don't name mixes the user couldn't open.
	ActiveSoundMixes.RemoveAll([](const FAudioActiveSoundMix& ActiveSoundMix)
	{
		return !UE::Audio::EditorScripting::CanReadAsset(ActiveSoundMix.SoundMix);
	});

	return ActiveSoundMixes;
}

FAudioSoundMixClassOverride UAudioRuntimeStateSubsystem::GetSoundMixClassOverride(
	const UObject* WorldContextObject,
	USoundMix* SoundMix,
	USoundClass* SoundClass) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;
	using namespace UE::Audio::EditorScripting;

	FAudioSoundMixClassOverride ClassOverride;

	const TCHAR* FunctionName = TEXT("GetSoundMixClassOverride");
	if (!SoundMix)
	{
		RaiseError(FunctionName, TEXT("SoundMix must not be None"));
		return ClassOverride;
	}

	if (!SoundClass)
	{
		RaiseError(FunctionName, TEXT("SoundClass must not be None"));
		return ClassOverride;
	}

	if (!CheckCanReadAsset(FunctionName, SoundMix) || !CheckCanReadAsset(FunctionName, SoundClass))
	{
		return ClassOverride;
	}

	FAudioDevice* AudioDevice = FindAudioDevice(FunctionName, WorldContextObject);
	if (!AudioDevice)
	{
		return ClassOverride;
	}

	const FSoundMixClassOverrideMap* OverrideMap = AudioDevice->GetSoundMixClassEffectOverrides().Find(SoundMix);
	const FSoundMixClassOverride* Override = OverrideMap ? OverrideMap->Find(SoundClass) : nullptr;

	// A finished clear stays in the map until the next device update removes it.
	if (!Override || Override->bIsCleared)
	{
		return ClassOverride;
	}

	ClassOverride.SoundClass = SoundClass;
	ClassOverride.VolumeAdjuster = Override->SoundClassAdjustor.VolumeAdjuster;
	ClassOverride.PitchAdjuster = Override->SoundClassAdjustor.PitchAdjuster;
	ClassOverride.bApplyToChildren = Override->SoundClassAdjustor.bApplyToChildren;
	ClassOverride.FadeTime = Override->FadeInTime;
	ClassOverride.bIsApplied = Override->bOverrideApplied;
	ClassOverride.bIsClearing = Override->bIsClearing;

	// Popping the mix leaves the interpolated values where they were, but none of it is in effect.
	if (Override->bOverrideApplied)
	{
		ClassOverride.CurrentVolume = Override->VolumeOverride.GetValue();
		ClassOverride.CurrentPitch = Override->PitchOverride.GetValue();
	}

	return ClassOverride;
}

FSoundClassProperties UAudioRuntimeStateSubsystem::GetSoundClassCurrentProperties(const UObject* WorldContextObject, USoundClass* SoundClass) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;
	using namespace UE::Audio::EditorScripting;

	const TCHAR* FunctionName = TEXT("GetSoundClassCurrentProperties");
	if (!SoundClass)
	{
		RaiseError(FunctionName, TEXT("SoundClass must not be None"));
		return GetDefaultProperties();
	}

	if (!CheckCanReadAsset(FunctionName, SoundClass))
	{
		return GetDefaultProperties();
	}

	FAudioDevice* AudioDevice = FindAudioDevice(FunctionName, WorldContextObject);
	if (!AudioDevice)
	{
		return GetDefaultProperties();
	}

	const FSoundClassProperties* CurrentProperties = AudioDevice->GetSoundClassCurrentProperties(SoundClass);
	if (!CurrentProperties)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("the audio device doesn't know '%s' yet; load or edit it first"), *ToDisplayPath(SoundClass)));
		return GetDefaultProperties();
	}

	return *CurrentProperties;
}

void UAudioRuntimeStateSubsystem::SetSoundClassSolo(USoundClass* SoundClass, bool bSolo)
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;

#if ENABLE_AUDIO_DEBUG
	if (::Audio::FAudioDebugger* Debugger = FindDebugger(TEXT("SetSoundClassSolo"), SoundClass, TEXT("SoundClass")))
	{
		Debugger->SetSoloSoundClass(SoundClass->GetFName(), bSolo);
	}
#else
	RaiseCompiledOut(TEXT("SetSoundClassSolo"));
#endif // ENABLE_AUDIO_DEBUG
}

void UAudioRuntimeStateSubsystem::SetSoundClassMute(USoundClass* SoundClass, bool bMute)
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;

#if ENABLE_AUDIO_DEBUG
	if (::Audio::FAudioDebugger* Debugger = FindDebugger(TEXT("SetSoundClassMute"), SoundClass, TEXT("SoundClass")))
	{
		Debugger->SetMuteSoundClass(SoundClass->GetFName(), bMute);
	}
#else
	RaiseCompiledOut(TEXT("SetSoundClassMute"));
#endif // ENABLE_AUDIO_DEBUG
}

bool UAudioRuntimeStateSubsystem::IsSoundClassSoloed(USoundClass* SoundClass) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;

#if ENABLE_AUDIO_DEBUG
	const ::Audio::FAudioDebugger* Debugger = FindDebugger(TEXT("IsSoundClassSoloed"), SoundClass, TEXT("SoundClass"));
	return Debugger && Debugger->IsSoundClassExplicitlySoloed(SoundClass->GetFName());
#else
	RaiseCompiledOut(TEXT("IsSoundClassSoloed"));
	return false;
#endif // ENABLE_AUDIO_DEBUG
}

bool UAudioRuntimeStateSubsystem::IsSoundClassMuted(USoundClass* SoundClass) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;

#if ENABLE_AUDIO_DEBUG
	const ::Audio::FAudioDebugger* Debugger = FindDebugger(TEXT("IsSoundClassMuted"), SoundClass, TEXT("SoundClass"));
	return Debugger && Debugger->IsSoundClassExplicitlyMuted(SoundClass->GetFName());
#else
	RaiseCompiledOut(TEXT("IsSoundClassMuted"));
	return false;
#endif // ENABLE_AUDIO_DEBUG
}

void UAudioRuntimeStateSubsystem::SetSubmixSolo(USoundSubmixBase* Submix, bool bSolo)
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;

#if ENABLE_AUDIO_DEBUG
	const TCHAR* FunctionName = TEXT("SetSubmixSolo");
	::Audio::FAudioDebugger* Debugger = FindDebugger(FunctionName, Submix, TEXT("Submix"));
	if (!Debugger)
	{
		return;
	}

	if (!Submix->IsA<USoundSubmixWithParentBase>())
	{
		UE::Audio::EditorScripting::RaiseError(FunctionName, FString::Printf(TEXT("'%s' is an endpoint submix, which can't be soloed"), *UE::Audio::EditorScripting::ToDisplayPath(Submix)));
		return;
	}

	Debugger->SetSoloSubmixChain(Submix->GetFName(), bSolo);
#else
	RaiseCompiledOut(TEXT("SetSubmixSolo"));
#endif // ENABLE_AUDIO_DEBUG
}

void UAudioRuntimeStateSubsystem::SetSubmixMute(USoundSubmixBase* Submix, bool bMute)
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;

#if ENABLE_AUDIO_DEBUG
	if (::Audio::FAudioDebugger* Debugger = FindDebugger(TEXT("SetSubmixMute"), Submix, TEXT("Submix")))
	{
		Debugger->SetMuteSubmix(Submix->GetFName(), bMute);
	}
#else
	RaiseCompiledOut(TEXT("SetSubmixMute"));
#endif // ENABLE_AUDIO_DEBUG
}

bool UAudioRuntimeStateSubsystem::IsSubmixSoloed(USoundSubmixBase* Submix) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;

#if ENABLE_AUDIO_DEBUG
	const ::Audio::FAudioDebugger* Debugger = FindDebugger(TEXT("IsSubmixSoloed"), Submix, TEXT("Submix"));
	return Debugger && Debugger->IsSubmixExplicitlySoloed(Submix->GetFName());
#else
	RaiseCompiledOut(TEXT("IsSubmixSoloed"));
	return false;
#endif // ENABLE_AUDIO_DEBUG
}

bool UAudioRuntimeStateSubsystem::IsSubmixMuted(USoundSubmixBase* Submix) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;

#if ENABLE_AUDIO_DEBUG
	const ::Audio::FAudioDebugger* Debugger = FindDebugger(TEXT("IsSubmixMuted"), Submix, TEXT("Submix"));
	return Debugger && Debugger->IsSubmixExplicitlyMuted(Submix->GetFName());
#else
	RaiseCompiledOut(TEXT("IsSubmixMuted"));
	return false;
#endif // ENABLE_AUDIO_DEBUG
}

void UAudioRuntimeStateSubsystem::SetSoundWaveSolo(USoundWave* SoundWave, bool bSolo)
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;

#if ENABLE_AUDIO_DEBUG
	SetSoloOrMute(TEXT("SetSoundWaveSolo"), SoundWave, TEXT("SoundWave"), &::Audio::FAudioDebugger::SetSoloSoundWave, bSolo);
#else
	RaiseCompiledOut(TEXT("SetSoundWaveSolo"));
#endif // ENABLE_AUDIO_DEBUG
}

void UAudioRuntimeStateSubsystem::SetSoundWaveMute(USoundWave* SoundWave, bool bMute)
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;

#if ENABLE_AUDIO_DEBUG
	SetSoloOrMute(TEXT("SetSoundWaveMute"), SoundWave, TEXT("SoundWave"), &::Audio::FAudioDebugger::SetMuteSoundWave, bMute);
#else
	RaiseCompiledOut(TEXT("SetSoundWaveMute"));
#endif // ENABLE_AUDIO_DEBUG
}

bool UAudioRuntimeStateSubsystem::IsSoundWaveSoloed(USoundWave* SoundWave) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;

#if ENABLE_AUDIO_DEBUG
	return IsExplicitlySoloedOrMuted(TEXT("IsSoundWaveSoloed"), SoundWave, TEXT("SoundWave"), &::Audio::FAudioDebugger::IsSoundWaveExplicitlySoloed);
#else
	RaiseCompiledOut(TEXT("IsSoundWaveSoloed"));
	return false;
#endif // ENABLE_AUDIO_DEBUG
}

bool UAudioRuntimeStateSubsystem::IsSoundWaveMuted(USoundWave* SoundWave) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;

#if ENABLE_AUDIO_DEBUG
	return IsExplicitlySoloedOrMuted(TEXT("IsSoundWaveMuted"), SoundWave, TEXT("SoundWave"), &::Audio::FAudioDebugger::IsSoundWaveExplicitlyMuted);
#else
	RaiseCompiledOut(TEXT("IsSoundWaveMuted"));
	return false;
#endif // ENABLE_AUDIO_DEBUG
}

void UAudioRuntimeStateSubsystem::SetSoundCueSolo(USoundCue* SoundCue, bool bSolo)
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;

#if ENABLE_AUDIO_DEBUG
	SetSoloOrMute(TEXT("SetSoundCueSolo"), SoundCue, TEXT("SoundCue"), &::Audio::FAudioDebugger::SetSoloSoundCue, bSolo);
#else
	RaiseCompiledOut(TEXT("SetSoundCueSolo"));
#endif // ENABLE_AUDIO_DEBUG
}

void UAudioRuntimeStateSubsystem::SetSoundCueMute(USoundCue* SoundCue, bool bMute)
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;

#if ENABLE_AUDIO_DEBUG
	SetSoloOrMute(TEXT("SetSoundCueMute"), SoundCue, TEXT("SoundCue"), &::Audio::FAudioDebugger::SetMuteSoundCue, bMute);
#else
	RaiseCompiledOut(TEXT("SetSoundCueMute"));
#endif // ENABLE_AUDIO_DEBUG
}

bool UAudioRuntimeStateSubsystem::IsSoundCueSoloed(USoundCue* SoundCue) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;

#if ENABLE_AUDIO_DEBUG
	return IsExplicitlySoloedOrMuted(TEXT("IsSoundCueSoloed"), SoundCue, TEXT("SoundCue"), &::Audio::FAudioDebugger::IsSoundCueExplicitlySoloed);
#else
	RaiseCompiledOut(TEXT("IsSoundCueSoloed"));
	return false;
#endif // ENABLE_AUDIO_DEBUG
}

bool UAudioRuntimeStateSubsystem::IsSoundCueMuted(USoundCue* SoundCue) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;

#if ENABLE_AUDIO_DEBUG
	return IsExplicitlySoloedOrMuted(TEXT("IsSoundCueMuted"), SoundCue, TEXT("SoundCue"), &::Audio::FAudioDebugger::IsSoundCueExplicitlyMuted);
#else
	RaiseCompiledOut(TEXT("IsSoundCueMuted"));
	return false;
#endif // ENABLE_AUDIO_DEBUG
}

void UAudioRuntimeStateSubsystem::ClearSoloAndMute()
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;

#if ENABLE_AUDIO_DEBUG
	if (::Audio::FAudioDebugger* Debugger = FindDebugger(TEXT("ClearSoloAndMute")))
	{
		Debugger->ClearMutesAndSolos();
	}
#else
	RaiseCompiledOut(TEXT("ClearSoloAndMute"));
#endif // ENABLE_AUDIO_DEBUG
}

FAudioSubmixEffectChain UAudioRuntimeStateSubsystem::GetSubmixEffectChain(const UObject* WorldContextObject, USoundSubmix* Submix) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;
	using namespace UE::Audio::EditorScripting;

	FAudioSubmixEffectChain SubmixEffectChain;

	const TCHAR* FunctionName = TEXT("GetSubmixEffectChain");
	if (!Submix)
	{
		RaiseError(FunctionName, TEXT("Submix must not be None"));
		return SubmixEffectChain;
	}

	if (!CheckCanReadAsset(FunctionName, Submix))
	{
		return SubmixEffectChain;
	}

	FAudioDevice* AudioDevice = FindAudioDevice(FunctionName, WorldContextObject);
	if (!AudioDevice)
	{
		return SubmixEffectChain;
	}

	Audio::FMixerSubmixPtr MixerSubmix = static_cast<Audio::FMixerDevice*>(AudioDevice)->GetSubmixInstance(Submix).Pin();
	if (!MixerSubmix.IsValid())
	{
		RaiseError(FunctionName, FString::Printf(TEXT("the audio device doesn't know '%s' yet; load or edit it first"), *ToDisplayPath(Submix)));
		return SubmixEffectChain;
	}

	SubmixEffectChain.EffectChain.Append(MixerSubmix->GetCurrentEffectChainPresets(SubmixEffectChain.bIsOverrideActive));

	// UEFN hides engine and game content, so don't name presets the user couldn't open.
	SubmixEffectChain.EffectChain.RemoveAll([](const TObjectPtr<USoundEffectSubmixPreset>& Preset)
	{
		return !CanReadAsset(Preset);
	});

	return SubmixEffectChain;
}

TArray<UAudioBus*> UAudioRuntimeStateSubsystem::GetAudioBusesRegisteredToSubmix(const UObject* WorldContextObject, USoundSubmix* Submix) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;
	using namespace UE::Audio::EditorScripting;

	TArray<UAudioBus*> AudioBuses;

	const TCHAR* FunctionName = TEXT("GetAudioBusesRegisteredToSubmix");
	if (!Submix)
	{
		RaiseError(FunctionName, TEXT("Submix must not be None"));
		return AudioBuses;
	}

	if (!CheckCanReadAsset(FunctionName, Submix))
	{
		return AudioBuses;
	}

	FAudioDevice* AudioDevice = FindAudioDevice(FunctionName, WorldContextObject);
	if (!AudioDevice)
	{
		return AudioBuses;
	}

	Audio::FMixerDevice* MixerDevice = static_cast<Audio::FMixerDevice*>(AudioDevice);
	if (!MixerDevice->GetSubmixInstance(Submix).IsValid())
	{
		RaiseError(FunctionName, FString::Printf(TEXT("the audio device doesn't know '%s' yet; load or edit it first"), *ToDisplayPath(Submix)));
		return AudioBuses;
	}

	if (const UAudioBusSubsystem* AudioBusSubsystem = MixerDevice->GetSubsystem<UAudioBusSubsystem>())
	{
		AudioBuses = AudioBusSubsystem->GetSubmixAudioBuses(*Submix);
	}

	// UEFN hides engine and game content, so don't name buses the user couldn't open.
	AudioBuses.RemoveAll([](const UAudioBus* AudioBus)
	{
		return !CanReadAsset(AudioBus);
	});

	return AudioBuses;
}

TArray<FSoundSubmixSendInfo> UAudioRuntimeStateSubsystem::GetAudioComponentSubmixSends(const UAudioComponent* AudioComponent) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;
	using namespace UE::Audio::EditorScripting;

	TArray<FSoundSubmixSendInfo> SubmixSends;

	const TCHAR* FunctionName = TEXT("GetAudioComponentSubmixSends");
	if (!AudioComponent)
	{
		RaiseError(FunctionName, TEXT("AudioComponent must not be None"));
		return SubmixSends;
	}

	// Off the game thread the active-sound command below would be deferred past this function's return.
	if (!IsInGameThread())
	{
		RaiseError(FunctionName, TEXT("must be called on the game thread"));
		return SubmixSends;
	}

	if (!FindAudioDevice(FunctionName, AudioComponent))
	{
		return SubmixSends;
	}

	if (AudioComponent->IsPlaying())
	{
		FAudioDevice* ComponentAudioDevice = AudioComponent->GetAudioDevice();
		if (!ComponentAudioDevice)
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' is playing but has no audio device"), *ToDisplayPath(AudioComponent)));
			return SubmixSends;
		}

		// With no audio thread the command runs here and now. Of several sounds playing at once, report one.
		ComponentAudioDevice->SendCommandToActiveSounds(AudioComponent->GetAudioComponentID(), [&SubmixSends](FActiveSound& ActiveSound)
		{
			if (SubmixSends.IsEmpty())
			{
				ActiveSound.GetSoundSubmixSends(SubmixSends);
			}
		});
	}
	else if (AudioComponent->Sound)
	{
		AudioComponent->Sound->GetSoundSubmixSends(SubmixSends);

		// Merged the way the active sound will merge them once Play hands them over.
		for (const FSoundSubmixSendInfo& PendingSend : AudioComponent->GetPendingSubmixSends())
		{
			FSoundSubmixSendInfo* ExistingSend = SubmixSends.FindByPredicate([&PendingSend](const FSoundSubmixSendInfo& Send)
			{
				return Send.SoundSubmix == PendingSend.SoundSubmix;
			});

			if (ExistingSend)
			{
				ExistingSend->SendLevel = PendingSend.SendLevel;
			}
			else
			{
				SubmixSends.Add(PendingSend);
			}
		}
	}

	// UEFN hides engine and game content, so don't name submixes the user couldn't open.
	SubmixSends.RemoveAll([](const FSoundSubmixSendInfo& Send)
	{
		return Send.SoundSubmix && !CanReadAsset(Send.SoundSubmix);
	});

	return SubmixSends;
}

FAudioFadingScale UAudioRuntimeStateSubsystem::GetGlobalPitchModulation(const UObject* WorldContextObject) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;

	FAudioFadingScale PitchModulation;

	FAudioDevice* AudioDevice = FindAudioDevice(TEXT("GetGlobalPitchModulation"), WorldContextObject);
	if (!AudioDevice)
	{
		return PitchModulation;
	}

	const FDynamicParameter& PitchScale = AudioDevice->GetGlobalPitchScale();
	PitchModulation.Value = PitchScale.GetValue();
	PitchModulation.TargetValue = PitchScale.GetTargetValue();
	return PitchModulation;
}

FAudioFadingScale UAudioRuntimeStateSubsystem::GetSoundClassDistanceScale(const UObject* WorldContextObject, USoundClass* SoundClass) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;
	using namespace UE::Audio::EditorScripting;

	FAudioFadingScale DistanceScale;

	const TCHAR* FunctionName = TEXT("GetSoundClassDistanceScale");
	if (!SoundClass)
	{
		RaiseError(FunctionName, TEXT("SoundClass must not be None"));
		return DistanceScale;
	}

	if (!CheckCanReadAsset(FunctionName, SoundClass))
	{
		return DistanceScale;
	}

	FAudioDevice* AudioDevice = FindAudioDevice(FunctionName, WorldContextObject);
	if (!AudioDevice)
	{
		return DistanceScale;
	}

	const FSoundClassDynamicProperties* DynamicProperties = AudioDevice->GetSoundClassDynamicProperties(SoundClass);
	if (!DynamicProperties)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("the audio device doesn't know '%s' yet; load or edit it first"), *ToDisplayPath(SoundClass)));
		return DistanceScale;
	}

	DistanceScale.Value = DynamicProperties->AttenuationScaleParam.GetValue();
	DistanceScale.TargetValue = DynamicProperties->AttenuationScaleParam.GetTargetValue();
	return DistanceScale;
}

FAudioListenerFocusScales UAudioRuntimeStateSubsystem::GetGlobalListenerFocusParameters(const UObject* WorldContextObject) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;

	FAudioListenerFocusScales FocusScales;

	FAudioDevice* AudioDevice = FindAudioDevice(TEXT("GetGlobalListenerFocusParameters"), WorldContextObject);
	if (!AudioDevice)
	{
		return FocusScales;
	}

	const FGlobalFocusSettings& FocusSettings = AudioDevice->GetGlobalFocusSettings();
	FocusScales.FocusAzimuthScale = FocusSettings.FocusAzimuthScale;
	FocusScales.NonFocusAzimuthScale = FocusSettings.NonFocusAzimuthScale;
	FocusScales.FocusDistanceScale = FocusSettings.FocusDistanceScale;
	FocusScales.NonFocusDistanceScale = FocusSettings.NonFocusDistanceScale;
	FocusScales.FocusVolumeScale = FocusSettings.FocusVolumeScale;
	FocusScales.NonFocusVolumeScale = FocusSettings.NonFocusVolumeScale;
	FocusScales.FocusPriorityScale = FocusSettings.FocusPriorityScale;
	FocusScales.NonFocusPriorityScale = FocusSettings.NonFocusPriorityScale;
	return FocusScales;
}

bool UAudioRuntimeStateSubsystem::IsRealTimeAudioMuted() const
{
	const UEditorEngine* Editor = UE::Audio::AudioRuntimeStateSubsystem::Private::FindEditor(TEXT("IsRealTimeAudioMuted"));
	return Editor ? Editor->IsRealTimeAudioMuted() : true;
}

void UAudioRuntimeStateSubsystem::SetRealTimeAudioMuted(bool bMuted)
{
	if (UEditorEngine* Editor = UE::Audio::AudioRuntimeStateSubsystem::Private::FindEditor(TEXT("SetRealTimeAudioMuted")))
	{
		Editor->MuteRealTimeAudio(bMuted);
	}
}

float UAudioRuntimeStateSubsystem::GetRealTimeAudioVolume() const
{
	const UEditorEngine* Editor = UE::Audio::AudioRuntimeStateSubsystem::Private::FindEditor(TEXT("GetRealTimeAudioVolume"));
	return Editor ? Editor->GetRealTimeAudioVolume() : 0.0f;
}

void UAudioRuntimeStateSubsystem::SetRealTimeAudioVolume(float Volume)
{
	using namespace UE::Audio::EditorScripting;

	const TCHAR* FunctionName = TEXT("SetRealTimeAudioVolume");

	// The toolbar control's slider only produces 0 to 1, and the editor multiplies every sound by this value.
	if (!FMath::IsFinite(Volume) || Volume < 0.0f || Volume > 1.0f)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("Volume must be between 0 and 1, got %f"), Volume));
		return;
	}

	if (UEditorEngine* Editor = UE::Audio::AudioRuntimeStateSubsystem::Private::FindEditor(FunctionName))
	{
		Editor->SetRealTimeAudioVolume(Volume);
	}
}

FAudioComponentBusRouting UAudioRuntimeStateSubsystem::GetAudioComponentBusRouting(const UAudioComponent* AudioComponent) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;
	using namespace UE::Audio::EditorScripting;

	FAudioComponentBusRouting BusRouting;

	const TCHAR* FunctionName = TEXT("GetAudioComponentBusRouting");
	if (!AudioComponent)
	{
		RaiseError(FunctionName, TEXT("AudioComponent must not be None"));
		return BusRouting;
	}

	// Off the game thread the active-sound command below would be deferred past this function's return.
	if (!IsInGameThread())
	{
		RaiseError(FunctionName, TEXT("must be called on the game thread"));
		return BusRouting;
	}

	if (!FindAudioDevice(FunctionName, AudioComponent))
	{
		return BusRouting;
	}

	TArray<FSoundSourceBusSendInfo>* const BusSendsByType[] = { &BusRouting.PreEffectBusSends, &BusRouting.PostEffectBusSends, &BusRouting.PostAttenuationBusSends };
	static_assert(UE_ARRAY_COUNT(BusSendsByType) == static_cast<int32>(EBusSendType::Count));

	if (AudioComponent->IsPlaying())
	{
		FAudioDevice* ComponentAudioDevice = AudioComponent->GetAudioDevice();
		if (!ComponentAudioDevice)
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' is playing but has no audio device"), *ToDisplayPath(AudioComponent)));
			return BusRouting;
		}

		// With no audio thread the command runs here and now. Of several sounds playing at once, report one.
		bool bFoundActiveSound = false;
		ComponentAudioDevice->SendCommandToActiveSounds(AudioComponent->GetAudioComponentID(), [&BusRouting, &BusSendsByType, &bFoundActiveSound](FActiveSound& ActiveSound)
		{
			if (bFoundActiveSound)
			{
				return;
			}
			bFoundActiveSound = true;

			for (int32 TypeIndex = 0; TypeIndex < static_cast<int32>(EBusSendType::Count); ++TypeIndex)
			{
				ActiveSound.GetBusSends(static_cast<EBusSendType>(TypeIndex), *BusSendsByType[TypeIndex]);
			}

			// Only set_output_to_bus_only sets these overrides.
			BusRouting.bOutputToBusOnlyOverridden = ActiveSound.bHasActiveMainSubmixOutputOverride;
			BusRouting.bOutputToBusOnly = ActiveSound.bHasActiveMainSubmixOutputOverride && !ActiveSound.bEnableMainSubmixOutputOverride;
			BusRouting.bBusSendsForcedOn = ActiveSound.bHasActiveBusSendRoutingOverride && ActiveSound.bEnableBusSendRoutingOverride;
		});

		if (!bFoundActiveSound)
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' is playing but its sound hasn't reached the audio device"), *ToDisplayPath(AudioComponent)));
			return FAudioComponentBusRouting();
		}
	}
	else
	{
		for (int32 TypeIndex = 0; TypeIndex < static_cast<int32>(EBusSendType::Count); ++TypeIndex)
		{
			const EBusSendType BusSendType = static_cast<EBusSendType>(TypeIndex);
			TArray<FSoundSourceBusSendInfo>& BusSends = *BusSendsByType[TypeIndex];
			if (AudioComponent->Sound)
			{
				AudioComponent->Sound->GetSoundSourceBusSends(BusSendType, BusSends);
			}

			// Duplicates the merge in FActiveSound::GetBusSends, which runs once Play hands the pending sends over.
			// If that merge changes, change this to match or the pre-Play read-back will disagree with the live one.
			TArray<FSoundSourceBusSendInfo> PendingBusSends;
			AudioComponent->GetPendingBusSends(BusSendType, PendingBusSends);
			for (const FSoundSourceBusSendInfo& PendingSend : PendingBusSends)
			{
				FSoundSourceBusSendInfo* ExistingSend = BusSends.FindByPredicate([&PendingSend](const FSoundSourceBusSendInfo& Send)
				{
					return (Send.SoundSourceBus && Send.SoundSourceBus == PendingSend.SoundSourceBus) || (Send.AudioBus && Send.AudioBus == PendingSend.AudioBus);
				});

				if (ExistingSend)
				{
					ExistingSend->SendLevel = PendingSend.SendLevel;
					ExistingSend->bEnableLPFCutoff = PendingSend.bEnableLPFCutoff;
					ExistingSend->LPFCutoff = PendingSend.LPFCutoff;
					ExistingSend->bEnableHPFCutoff = PendingSend.bEnableHPFCutoff;
					ExistingSend->HPFCutoff = PendingSend.HPFCutoff;
				}
				else
				{
					BusSends.Add(PendingSend);
				}
			}
		}

		const TOptional<bool> PendingOutputToBusOnly = AudioComponent->GetPendingOutputToBusOnly();
		BusRouting.bOutputToBusOnlyOverridden = PendingOutputToBusOnly.IsSet();
		BusRouting.bOutputToBusOnly = PendingOutputToBusOnly.Get(false);
		BusRouting.bBusSendsForcedOn = AudioComponent->HasPendingBusSendsForcedOn();
	}

	// UEFN hides engine and game content, so don't name buses or curves the user couldn't open.
	for (TArray<FSoundSourceBusSendInfo>* BusSends : BusSendsByType)
	{
		BusSends->RemoveAll([](const FSoundSourceBusSendInfo& Send)
		{
			return (Send.SoundSourceBus && !CanReadAsset(Send.SoundSourceBus)) || (Send.AudioBus && !CanReadAsset(Send.AudioBus));
		});
		for (FSoundSourceBusSendInfo& Send : *BusSends)
		{
			if (Send.CustomSendLevelCurve.ExternalCurve && !CanReadAsset(Send.CustomSendLevelCurve.ExternalCurve))
			{
				Send.CustomSendLevelCurve.ExternalCurve = nullptr;
			}
		}
	}

	return BusRouting;
}

FAudioSubmixAnalysisState UAudioRuntimeStateSubsystem::GetSubmixAnalysisState(const UObject* WorldContextObject, USoundSubmix* Submix) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;
	using namespace UE::Audio::EditorScripting;

	FAudioSubmixAnalysisState AnalysisState;

	const TCHAR* FunctionName = TEXT("GetSubmixAnalysisState");
	if (!Submix)
	{
		RaiseError(FunctionName, TEXT("Submix must not be None"));
		return AnalysisState;
	}

	if (!CheckCanReadAsset(FunctionName, Submix))
	{
		return AnalysisState;
	}

	FAudioDevice* AudioDevice = FindAudioDevice(FunctionName, WorldContextObject);
	if (!AudioDevice)
	{
		return AnalysisState;
	}

	// Starting and stopping run on the audio thread, which FindAudioDevice made sure is this one.
	Audio::FMixerSubmixPtr MixerSubmix = static_cast<Audio::FMixerDevice*>(AudioDevice)->GetSubmixInstance(Submix).Pin();
	if (!MixerSubmix.IsValid())
	{
		RaiseError(FunctionName, FString::Printf(TEXT("the audio device doesn't know '%s' yet; load or edit it first"), *ToDisplayPath(Submix)));
		return AnalysisState;
	}

	AnalysisState.bIsEnvelopeFollowing = MixerSubmix->IsEnvelopeFollowing();
	AnalysisState.bIsSpectrumAnalyzing = MixerSubmix->IsSpectrumAnalyzing();
	if (AnalysisState.bIsSpectrumAnalyzing)
	{
		const FSoundSpectrumAnalyzerSettings& Settings = MixerSubmix->GetSpectrumAnalyzerSettings();
		AnalysisState.FFTSize = Settings.FFTSize;
		AnalysisState.InterpolationMethod = Settings.InterpolationMethod;
		AnalysisState.WindowType = Settings.WindowType;
		AnalysisState.HopSize = Settings.HopSize;
		AnalysisState.SpectrumType = Settings.SpectrumType;
	}
	return AnalysisState;
}

FAudioSubmixLevels UAudioRuntimeStateSubsystem::GetSubmixLevels(const UObject* WorldContextObject, USoundSubmix* Submix) const
{
	using namespace UE::Audio::AudioRuntimeStateSubsystem::Private;
	using namespace UE::Audio::EditorScripting;

	FAudioSubmixLevels SubmixLevels;

	const TCHAR* FunctionName = TEXT("GetSubmixLevels");
	if (!Submix)
	{
		RaiseError(FunctionName, TEXT("Submix must not be None"));
		return SubmixLevels;
	}

	if (!CheckCanReadAsset(FunctionName, Submix))
	{
		return SubmixLevels;
	}

	FAudioDevice* AudioDevice = FindAudioDevice(FunctionName, WorldContextObject);
	if (!AudioDevice)
	{
		return SubmixLevels;
	}

	Audio::FMixerDevice* MixerDevice = static_cast<Audio::FMixerDevice*>(AudioDevice);
	if (!MixerDevice->GetSubmixInstance(Submix).IsValid())
	{
		RaiseError(FunctionName, FString::Printf(TEXT("the audio device doesn't know '%s' yet; load or edit it first"), *ToDisplayPath(Submix)));
		return SubmixLevels;
	}

	const FSoundSubmixRequestedLevels RequestedLevels = Submix->GetRequestedLevels(AudioDevice->DeviceID);
	SubmixLevels.OutputVolume = RequestedLevels.OutputVolume;
	SubmixLevels.WetLevel = RequestedLevels.WetLevel;
	SubmixLevels.DryLevel = RequestedLevels.DryLevel;
	return SubmixLevels;
}
