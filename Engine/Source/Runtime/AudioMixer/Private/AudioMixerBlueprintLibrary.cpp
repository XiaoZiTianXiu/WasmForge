// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioMixerBlueprintLibrary.h"

#include "Algo/Transform.h"
#include "Async/Async.h"
#include "AudioBusSubsystem.h"
#include "AudioCompressionSettingsUtils.h"
#include "AudioDevice.h"
#include "AudioDeviceManager.h"
#include "AudioMixerDevice.h"
#include "AudioMixerOutputDevicePrivate.h"
#include "AudioMixerSubmix.h"
#include "ContentStreaming.h"
#include "Containers/Ticker.h"
#include "CoreMinimal.h"
#include "DSP/ConstantQ.h"
#include "DSP/FloatArrayMath.h"
#include "DSP/SpectrumAnalyzer.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Sound/SampleBufferIO.h"
#include "Sound/SoundEffectPreset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AudioMixerBlueprintLibrary)

static_assert(static_cast<uint8>(Audio::EDeviceRenderMode::Realtime) == static_cast<uint8>(EAudioDeviceRenderMode::Realtime), "EAudioDeviceRenderMode must match Audio::EDeviceRenderMode");
static_assert(static_cast<uint8>(Audio::EDeviceRenderMode::NonRealtime) == static_cast<uint8>(EAudioDeviceRenderMode::NonRealtime), "EAudioDeviceRenderMode must match Audio::EDeviceRenderMode");
static_assert(static_cast<uint8>(Audio::EDeviceRenderMode::Deterministic) == static_cast<uint8>(EAudioDeviceRenderMode::Deterministic), "EAudioDeviceRenderMode must match Audio::EDeviceRenderMode");

namespace UE::Audio::MixerBlueprintLibraryPrivate
{
	// Logs for callers with no script frame, and raises for Blueprint and Python callers.
	static void RaiseError(const ANSICHAR* FunctionName, const FString& Reason)
	{
		const FString Message = FString::Printf(TEXT("%hs: %s"), FunctionName, *Reason);
		UE_LOGF(LogAudioMixer, Warning, "%ls", *Message);
		UKismetSystemLibrary::RaiseScriptError(Message);
	}

	static bool ValidateSubmixArgument(const ANSICHAR* FunctionName, const USoundSubmix* SoundSubmix)
	{
		if (!SoundSubmix)
		{
			RaiseError(FunctionName, TEXT("SoundSubmix must not be None"));
			return false;
		}
		return true;
	}

	// The chain itself changes on the audio render thread, so only an index that can never be valid is caught here.
	static bool ValidateChainIndex(const ANSICHAR* FunctionName, int32 SubmixChainIndex)
	{
		if (SubmixChainIndex < 0)
		{
			RaiseError(FunctionName, FString::Printf(TEXT("SubmixChainIndex %d must not be negative"), SubmixChainIndex));
			return false;
		}
		return true;
	}

	// Only for calls meant to apply something. Clearing or removing from a submix that isn't running is already done,
	// and callers do it defensively, for example while a submix's registration is still queued.
	static bool ValidateSubmixIsRunning(const ANSICHAR* FunctionName, const ::Audio::FMixerDevice& MixerDevice, const USoundSubmix& SoundSubmix)
	{
		if (!MixerDevice.GetSubmixInstance(&SoundSubmix).IsValid())
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' isn't running on this audio device"), *SoundSubmix.GetPathName()));
			return false;
		}
		return true;
	}

	// Recording failures are already logged where they're found, so this only raises. USoundSubmix's recording functions, in
	// Engine, define the killswitch; it's looked up each time rather than cached, so a re-registered variable is still found.
	static void RaiseRecordingError(const ANSICHAR* FunctionName, const FString& Reason)
	{
		const IConsoleVariable* RaiseErrors = IConsoleManager::Get().FindConsoleVariable(TEXT("au.SubmixRecording.RaiseScriptErrors"));
		if (!RaiseErrors || RaiseErrors->GetBool())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: %s"), FunctionName, *Reason));
		}
	}

	static FString GetRecordedSubmixName(const USoundSubmix* SoundSubmix)
	{
		return SoundSubmix ? FString::Printf(TEXT("'%s'"), *SoundSubmix->GetPathName()) : FString(TEXT("the Main Submix"));
	}

	// The device reads the Main Submix's analysis in place of one it doesn't have, which would pass off Main's results as that
	// Submix's, so only None means Main here.
	static bool ValidateAnalyzedSubmix(const ANSICHAR* FunctionName, const ::Audio::FMixerDevice& MixerDevice, const USoundSubmix* SoundSubmix)
	{
		return !SoundSubmix || ValidateSubmixIsRunning(FunctionName, MixerDevice, *SoundSubmix);
	}
}

namespace UE::Audio::OutputDevicePrivate
{
	void MarkCurrentOutputDevice(TArray<FAudioOutputDeviceInfo>& InOutDevices, const FString& CurrentDeviceId)
	{
		for (FAudioOutputDeviceInfo& Device : InOutDevices)
		{
			Device.bIsCurrentDevice = (Device.DeviceId == CurrentDeviceId);
		}
	}

	bool IsOnRequestedOutputDevice(const TArray<FString>& AcceptedDeviceIds, const ::Audio::FAudioPlatformDeviceInfo& CurrentDevice)
	{
		if (AcceptedDeviceIds.IsEmpty())
		{
			return CurrentDevice.bIsSystemDefault;
		}
		return AcceptedDeviceIds.Contains(CurrentDevice.DeviceId);
	}

	// Audio thread only. Unset when the platform's device cache doesn't know the id: backends with a cache accept such
	// a swap, close the current device and fall back to the null renderer, so it must never be requested.
	static TOptional<TArray<FString>> ResolveAcceptedDeviceIds(::Audio::IAudioMixerPlatformInterface& MixerPlatform, const FString& RequestedDeviceId)
	{
		::Audio::IAudioPlatformDeviceInfoCache* DeviceInfoCache = MixerPlatform.GetDeviceInfoCache();
		if (!DeviceInfoCache)
		{
			return RequestedDeviceId.IsEmpty() ? TArray<FString>() : TArray<FString>({ RequestedDeviceId });
		}

		if (RequestedDeviceId.IsEmpty())
		{
			// The current device's bIsSystemDefault is a snapshot from when it opened, so ask the cache instead.
			TOptional<::Audio::FAudioPlatformDeviceInfo> DefaultDevice = DeviceInfoCache->FindDefaultOutputDevice();
			return DefaultDevice.IsSet() ? TArray<FString>({ DefaultDevice->DeviceId }) : TArray<FString>();
		}

		const FName RequestedDeviceName(*RequestedDeviceId);
		if (DeviceInfoCache->IsAggregateHardwareDeviceId(RequestedDeviceName))
		{
			// While an aggregate is open, the platform reports its first logical device as the current one.
			TArray<FString> AcceptedDeviceIds;
			for (const ::Audio::FAudioPlatformDeviceInfo& LogicalDevice : DeviceInfoCache->GetLogicalAggregateDevices(RequestedDeviceName, ::Audio::EDeviceEndpointType::Render))
			{
				AcceptedDeviceIds.Add(LogicalDevice.DeviceId);
			}
			return AcceptedDeviceIds.IsEmpty() ? TOptional<TArray<FString>>() : TOptional<TArray<FString>>(MoveTemp(AcceptedDeviceIds));
		}

		if (!DeviceInfoCache->FindActiveOutputDevice(RequestedDeviceName).IsSet())
		{
			return {};
		}
		return TArray<FString>({ RequestedDeviceId });
	}

	// Long enough for a slow device to open. A swap still in flight at the timeout, or replaced by a swap the
	// platform started itself, reports Failure.
	static constexpr double DeviceSwapTimeoutSeconds = 10.0;
	static constexpr float DeviceSwapPollIntervalSeconds = 0.05f;

	struct FPendingDeviceSwap
	{
		::Audio::FDeviceId AudioDeviceId = INDEX_NONE;
		FString RequestedDeviceId;
		TArray<FString> AcceptedDeviceIds;
		FOnCompletedDeviceSwap OnCompletedDeviceSwap;
		double TimeoutTime = 0.0;

		// Game thread only.
		bool bCheckInFlight = false;
		bool bFinished = false;
	};

	static FSwapAudioOutputResult MakeDeviceSwapResult(const FString& RequestedDeviceId, const FString& CurrentDeviceId, ESwapAudioOutputDeviceResultState Result)
	{
		FSwapAudioOutputResult SwapResult;
		SwapResult.CurrentDeviceId = CurrentDeviceId;
		SwapResult.RequestedDeviceId = RequestedDeviceId;
		SwapResult.Result = Result;
		return SwapResult;
	}

	// Audio thread only.
	static void ReportDeviceSwapResult(const FOnCompletedDeviceSwap& OnCompletedDeviceSwap, const FString& RequestedDeviceId, const FString& CurrentDeviceId, ESwapAudioOutputDeviceResultState Result)
	{
		FAudioThread::RunCommandOnGameThread([OnCompletedDeviceSwap, SwapResult = MakeDeviceSwapResult(RequestedDeviceId, CurrentDeviceId, Result)]()
		{
			OnCompletedDeviceSwap.ExecuteIfBound(SwapResult);
		});
	}

	// Device swaps finish later on the audio render side, and the platform's current device can only be read on the
	// audio thread, so each check hops there and back. The platform doesn't expose whether a swap is still running, so
	// a request for the device already in use (or an aggregate's first logical device) can report Success while that
	// device is being reopened.
	static void WaitForDeviceSwap(const TSharedRef<FPendingDeviceSwap>& PendingSwap)
	{
		FTSTicker::GetCoreTicker().AddTicker(TEXT("SwapAudioOutputDevice"), DeviceSwapPollIntervalSeconds, [PendingSwap](float)
		{
			if (!PendingSwap->bFinished && !PendingSwap->bCheckInFlight)
			{
				PendingSwap->bCheckInFlight = true;
				const bool bTimedOut = FPlatformTime::Seconds() >= PendingSwap->TimeoutTime;
				FAudioThread::RunCommandOnAudioThread([PendingSwap, bTimedOut]()
				{
					TOptional<FString> CurrentDeviceId;
					bool bIsComplete = false;

					FAudioDeviceManager* DeviceManager = FAudioDeviceManager::Get();
					if (FAudioDevice* AudioDevice = DeviceManager ? DeviceManager->GetAudioDeviceRaw(PendingSwap->AudioDeviceId) : nullptr)
					{
						if (::Audio::IAudioMixerPlatformInterface* MixerPlatform = static_cast<::Audio::FMixerDevice*>(AudioDevice)->GetAudioMixerPlatform())
						{
							const ::Audio::FAudioPlatformDeviceInfo CurrentDevice = MixerPlatform->GetPlatformDeviceInfo();
							CurrentDeviceId = CurrentDevice.DeviceId;
							bIsComplete = IsOnRequestedOutputDevice(PendingSwap->AcceptedDeviceIds, CurrentDevice);
						}
					}

					FAudioThread::RunCommandOnGameThread([PendingSwap, CurrentDeviceId = MoveTemp(CurrentDeviceId), bIsComplete, bTimedOut]()
					{
						PendingSwap->bCheckInFlight = false;
						if (!CurrentDeviceId.IsSet())
						{
							UE_LOGF(LogAudioMixer, Warning, "SwapAudioOutputDevice: the audio device went away before the swap to '%ls' finished.", *PendingSwap->RequestedDeviceId);
							PendingSwap->bFinished = true;
							PendingSwap->OnCompletedDeviceSwap.ExecuteIfBound(MakeDeviceSwapResult(PendingSwap->RequestedDeviceId, FString(), ESwapAudioOutputDeviceResultState::Failure));
						}
						else if (bIsComplete || bTimedOut)
						{
							UE_CLOGF(!bIsComplete, LogAudioMixer, Warning, "SwapAudioOutputDevice: still on '%ls' %.0f s after requesting '%ls'.",
								**CurrentDeviceId, DeviceSwapTimeoutSeconds, *PendingSwap->RequestedDeviceId);
							PendingSwap->bFinished = true;
							PendingSwap->OnCompletedDeviceSwap.ExecuteIfBound(MakeDeviceSwapResult(PendingSwap->RequestedDeviceId, CurrentDeviceId.GetValue(),
								bIsComplete ? ESwapAudioOutputDeviceResultState::Success : ESwapAudioOutputDeviceResultState::Failure));
						}
					});
				});
			}
			return !PendingSwap->bFinished;
		});
	}
}

// This is our global recording task:
static TUniquePtr<Audio::FAudioRecordingData> RecordingData;

FAudioOutputDeviceInfo::FAudioOutputDeviceInfo(const Audio::FAudioPlatformDeviceInfo& InDeviceInfo)
	: Name(InDeviceInfo.Name)
	, DeviceId(InDeviceInfo.DeviceId)
	, NumChannels(InDeviceInfo.NumChannels)
	, SampleRate(InDeviceInfo.SampleRate)
	, Format(EAudioMixerStreamDataFormatType(InDeviceInfo.Format))
	, bIsSystemDefault(InDeviceInfo.bIsSystemDefault)
	, bIsCurrentDevice(false)
{
	for (EAudioMixerChannel::Type i : InDeviceInfo.OutputChannelArray)
	{
		OutputChannelArray.Emplace(EAudioMixerChannelType(i));
	}

}

FString UAudioMixerBlueprintLibrary::Conv_AudioOutputDeviceInfoToString(const FAudioOutputDeviceInfo& InDeviceInfo)
{
	FString output = FString::Printf(TEXT("Device Name: %s, \nDevice Id: %s, \nNum Channels: %u, \nSample Rate: %u, \nFormat: %s,  \nIs System Default: %u, \n"),
		*InDeviceInfo.Name, *InDeviceInfo.DeviceId, InDeviceInfo.NumChannels, InDeviceInfo.SampleRate,
		*DataFormatAsString(EAudioMixerStreamDataFormatType(InDeviceInfo.Format)), InDeviceInfo.bIsSystemDefault);

	output.Append("Output Channel Array: \n");

	for (int32 i = 0; i < InDeviceInfo.NumChannels; ++i)
	{
		if (i < InDeviceInfo.OutputChannelArray.Num())
		{
			output += FString::Printf(TEXT("	%d: %s \n"), i, ToString(InDeviceInfo.OutputChannelArray[i]));
		}
	}

	return output;
}

FString DataFormatAsString(EAudioMixerStreamDataFormatType type)
{
	switch (type)
	{
	case EAudioMixerStreamDataFormatType::Unknown:
		return FString("Unknown");
	case EAudioMixerStreamDataFormatType::Float:
		return FString("Float");
	case EAudioMixerStreamDataFormatType::Int16:
		return FString("Int16");
	case EAudioMixerStreamDataFormatType::Unsupported:
		return FString("Unsupported");
	default:
		return FString("Invalid Format Type");
	}
}


void UAudioMixerBlueprintLibrary::AddMasterSubmixEffect(const UObject* WorldContextObject, USoundEffectSubmixPreset* SubmixEffectPreset)
{
	if (!SubmixEffectPreset)
	{
		UE_LOGF(LogAudioMixer, Warning, "AddMasterSubmixEffect was passed invalid submix effect preset");
		return;
	}

	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		FSoundEffectSubmixInitData InitData;
		InitData.SampleRate = MixerDevice->GetSampleRate();
		InitData.DeviceID = MixerDevice->DeviceID;
		InitData.PresetSettings = nullptr;
		InitData.ParentPresetUniqueId = SubmixEffectPreset->GetUniqueID();

		// Immediately create a new sound effect base here before the object becomes potentially invalidated
		TSoundEffectSubmixPtr SoundEffectSubmix = USoundEffectPreset::CreateInstance<FSoundEffectSubmixInitData, FSoundEffectSubmix>(InitData, *SubmixEffectPreset);
		SoundEffectSubmix->SetEnabled(true);

		MixerDevice->AddMasterSubmixEffect(SoundEffectSubmix);
	}
}

void UAudioMixerBlueprintLibrary::RemoveMasterSubmixEffect(const UObject* WorldContextObject, USoundEffectSubmixPreset* SubmixEffectPreset)
{
	if (!SubmixEffectPreset)
	{
		UE_LOGF(LogAudioMixer, Warning, "RemoveMasterSubmixEffect was passed invalid submix effect preset");
		return;
	}

	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		// Get the unique id for the preset object on the game thread. Used to refer to the object on audio render thread.
		uint32 SubmixPresetUniqueId = SubmixEffectPreset->GetUniqueID();

		MixerDevice->RemoveMasterSubmixEffect(SubmixPresetUniqueId);
	}
}

void UAudioMixerBlueprintLibrary::ClearMasterSubmixEffects(const UObject* WorldContextObject)
{
	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		MixerDevice->ClearMasterSubmixEffects();
	}
}

int32 UAudioMixerBlueprintLibrary::AddSubmixEffect(const UObject* WorldContextObject, USoundSubmix* InSoundSubmix, USoundEffectSubmixPreset* SubmixEffectPreset)
{
	using namespace UE::Audio::MixerBlueprintLibraryPrivate;

	const ANSICHAR* FunctionName = "AddSubmixEffect";
	if (!ValidateSubmixArgument(FunctionName, InSoundSubmix))
	{
		return 0;
	}
	if (!SubmixEffectPreset)
	{
		RaiseError(FunctionName, TEXT("SubmixEffectPreset must not be None"));
		return 0;
	}

	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		if (!ValidateSubmixIsRunning(FunctionName, *MixerDevice, *InSoundSubmix))
		{
			return 0;
		}

		FSoundEffectSubmixInitData InitData;
		InitData.DeviceID = MixerDevice->DeviceID;
		InitData.SampleRate = MixerDevice->GetSampleRate();
		InitData.ParentPresetUniqueId = SubmixEffectPreset->GetUniqueID();

		TSoundEffectSubmixPtr SoundEffectSubmix = USoundEffectPreset::CreateInstance<FSoundEffectSubmixInitData, FSoundEffectSubmix>(InitData, *SubmixEffectPreset);
		SoundEffectSubmix->SetEnabled(true);

		return MixerDevice->AddSubmixEffect(InSoundSubmix, SoundEffectSubmix);
	}

	return 0;
}

void UAudioMixerBlueprintLibrary::RemoveSubmixEffectPreset(const UObject* WorldContextObject, USoundSubmix* InSoundSubmix, USoundEffectSubmixPreset* InSubmixEffectPreset)
{
	RemoveSubmixEffect(WorldContextObject, InSoundSubmix, InSubmixEffectPreset);
}

void UAudioMixerBlueprintLibrary::RemoveSubmixEffect(const UObject* WorldContextObject, USoundSubmix* InSoundSubmix, USoundEffectSubmixPreset* InSubmixEffectPreset)
{
	using namespace UE::Audio::MixerBlueprintLibraryPrivate;

	const ANSICHAR* FunctionName = "RemoveSubmixEffect";
	if (!ValidateSubmixArgument(FunctionName, InSoundSubmix))
	{
		return;
	}
	if (!InSubmixEffectPreset)
	{
		RaiseError(FunctionName, TEXT("SubmixEffectPreset must not be None"));
		return;
	}

	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		MixerDevice->RemoveSubmixEffect(InSoundSubmix, InSubmixEffectPreset->GetUniqueID());
	}
}

void UAudioMixerBlueprintLibrary::RemoveSubmixEffectPresetAtIndex(const UObject* WorldContextObject, USoundSubmix* InSoundSubmix, int32 SubmixChainIndex)
{
	RemoveSubmixEffectAtIndex(WorldContextObject, InSoundSubmix, SubmixChainIndex);
}

void UAudioMixerBlueprintLibrary::RemoveSubmixEffectAtIndex(const UObject* WorldContextObject, USoundSubmix* InSoundSubmix, int32 SubmixChainIndex)
{
	using namespace UE::Audio::MixerBlueprintLibraryPrivate;

	const ANSICHAR* FunctionName = "RemoveSubmixEffectAtIndex";
	if (!ValidateSubmixArgument(FunctionName, InSoundSubmix) || !ValidateChainIndex(FunctionName, SubmixChainIndex))
	{
		return;
	}

	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		MixerDevice->RemoveSubmixEffectAtIndex(InSoundSubmix, SubmixChainIndex);
	}
}

void UAudioMixerBlueprintLibrary::ReplaceSoundEffectSubmix(const UObject* WorldContextObject, USoundSubmix* InSoundSubmix, int32 SubmixChainIndex, USoundEffectSubmixPreset* SubmixEffectPreset)
{
	ReplaceSubmixEffect(WorldContextObject, InSoundSubmix, SubmixChainIndex, SubmixEffectPreset);
}

void UAudioMixerBlueprintLibrary::ReplaceSubmixEffect(const UObject* WorldContextObject, USoundSubmix* InSoundSubmix, int32 SubmixChainIndex, USoundEffectSubmixPreset* SubmixEffectPreset)
{
	using namespace UE::Audio::MixerBlueprintLibraryPrivate;

	const ANSICHAR* FunctionName = "ReplaceSubmixEffect";
	if (!ValidateSubmixArgument(FunctionName, InSoundSubmix) || !ValidateChainIndex(FunctionName, SubmixChainIndex))
	{
		return;
	}
	if (!SubmixEffectPreset)
	{
		RaiseError(FunctionName, TEXT("SubmixEffectPreset must not be None"));
		return;
	}

	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		if (!ValidateSubmixIsRunning(FunctionName, *MixerDevice, *InSoundSubmix))
		{
			return;
		}

		// RemoveSubmixEffect finds an effect by its preset id, so the replacement needs one as AddSubmixEffect's effects do.
		FSoundEffectSubmixInitData InitData;
		InitData.DeviceID = MixerDevice->DeviceID;
		InitData.SampleRate = MixerDevice->GetSampleRate();
		InitData.ParentPresetUniqueId = SubmixEffectPreset->GetUniqueID();

		TSoundEffectSubmixPtr SoundEffectSubmix = USoundEffectPreset::CreateInstance<FSoundEffectSubmixInitData, FSoundEffectSubmix>(InitData, *SubmixEffectPreset);
		SoundEffectSubmix->SetEnabled(true);

		MixerDevice->ReplaceSoundEffectSubmix(InSoundSubmix, SubmixChainIndex, SoundEffectSubmix);
	}
}

void UAudioMixerBlueprintLibrary::ClearSubmixEffects(const UObject* WorldContextObject, USoundSubmix* InSoundSubmix)
{
	using namespace UE::Audio::MixerBlueprintLibraryPrivate;

	const ANSICHAR* FunctionName = "ClearSubmixEffects";
	if (!ValidateSubmixArgument(FunctionName, InSoundSubmix))
	{
		return;
	}

	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		MixerDevice->ClearSubmixEffects(InSoundSubmix);
	}
}

void UAudioMixerBlueprintLibrary::SetSubmixEffectChainOverride(const UObject* WorldContextObject, USoundSubmix* InSoundSubmix, TArray<USoundEffectSubmixPreset*> InSubmixEffectPresetChain, float InFadeTimeSec)
{
	using namespace UE::Audio::MixerBlueprintLibraryPrivate;

	const ANSICHAR* FunctionName = "SetSubmixEffectChainOverride";
	if (!ValidateSubmixArgument(FunctionName, InSoundSubmix))
	{
		return;
	}
	if (!InSubmixEffectPresetChain.ContainsByPredicate([](const USoundEffectSubmixPreset* Preset) { return Preset != nullptr; }))
	{
		RaiseError(FunctionName, TEXT("SubmixEffectPresetChain must contain at least one preset"));
		return;
	}

	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		if (!ValidateSubmixIsRunning(FunctionName, *MixerDevice, *InSoundSubmix))
		{
			return;
		}

		TArray<FSoundEffectSubmixPtr> NewSubmixEffectPresetChain;

		for (USoundEffectSubmixPreset* SubmixEffectPreset : InSubmixEffectPresetChain)
		{
			if (SubmixEffectPreset)
			{
				FSoundEffectSubmixInitData InitData;
				InitData.DeviceID = MixerDevice->DeviceID;
				InitData.SampleRate = MixerDevice->GetSampleRate();
				InitData.ParentPresetUniqueId = SubmixEffectPreset->GetUniqueID();

				TSoundEffectSubmixPtr SoundEffectSubmix = USoundEffectPreset::CreateInstance<FSoundEffectSubmixInitData, FSoundEffectSubmix>(InitData, *SubmixEffectPreset);
				SoundEffectSubmix->SetEnabled(true);

				NewSubmixEffectPresetChain.Add(SoundEffectSubmix);
			}
		}

		MixerDevice->SetSubmixEffectChainOverride(InSoundSubmix, NewSubmixEffectPresetChain, InFadeTimeSec);
	}
}

void UAudioMixerBlueprintLibrary::ClearSubmixEffectChainOverride(const UObject* WorldContextObject, USoundSubmix* InSoundSubmix, float InFadeTimeSec)
{
	using namespace UE::Audio::MixerBlueprintLibraryPrivate;

	const ANSICHAR* FunctionName = "ClearSubmixEffectChainOverride";
	if (!ValidateSubmixArgument(FunctionName, InSoundSubmix))
	{
		return;
	}

	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		MixerDevice->ClearSubmixEffectChainOverride(InSoundSubmix, InFadeTimeSec);
	}
}

void UAudioMixerBlueprintLibrary::StartRecordingOutput(const UObject* WorldContextObject, float ExpectedDuration, USoundSubmix* SubmixToRecord)
{
	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		MixerDevice->StartRecording(SubmixToRecord, ExpectedDuration);
	}
	else
	{
		UE_LOGF(LogAudioMixer, Error, "Output recording is an audio mixer only feature.");
		UE::Audio::MixerBlueprintLibraryPrivate::RaiseRecordingError("StartRecordingOutput",
			FString::Printf(TEXT("'%s' has no audio device"), *GetNameSafe(WorldContextObject)));
	}
}

USoundWave* UAudioMixerBlueprintLibrary::StopRecordingOutput(const UObject* WorldContextObject, EAudioRecordingExportType ExportType, const FString& Name, FString Path, USoundSubmix* SubmixToRecord, USoundWave* ExistingSoundWaveToOverwrite)
{
	// Name and Path come from Blueprint, so the file has to stay in the bounce folder.
	if (ExportType == EAudioRecordingExportType::WavFile && !Audio::CanWriteBouncedWavFile(Name, Path))
	{
		if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
		{
			float SampleRate = 0.0f;
			float ChannelCount = 0.0f;
			MixerDevice->StopRecording(SubmixToRecord, ChannelCount, SampleRate);
		}
		UE::Audio::MixerBlueprintLibraryPrivate::RaiseRecordingError("StopRecordingOutput", FString::Printf(
			TEXT("can't write wav file '%s' in '%s': Name must be a plain file name, and Path a folder relative to Saved/BouncedWavFiles without '..'"),
			*Name, *Path));
		return nullptr;
	}

	return StopRecordingOutputToAnyPath(WorldContextObject, ExportType, Name, Path, SubmixToRecord, ExistingSoundWaveToOverwrite);
}

USoundWave* UAudioMixerBlueprintLibrary::StopRecordingOutputToAnyPath(const UObject* WorldContextObject, EAudioRecordingExportType ExportType, const FString& Name, const FString& Path, USoundSubmix* SubmixToRecord, USoundWave* ExistingSoundWaveToOverwrite)
{
	using namespace UE::Audio::MixerBlueprintLibraryPrivate;

	// Scripts reach this through StopRecordingOutput, so the errors carry that name.
	constexpr const ANSICHAR* ScriptFunctionName = "StopRecordingOutput";

	if (RecordingData.IsValid())
	{
		UE_LOGF(LogAudioMixer, Warning, "Abandoning existing write operation. If you'd like to export multiple submix recordings at the same time, use Start/Finish Recording Submix Output instead.");
	}

	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		float SampleRate;
		float ChannelCount;

		// call the thing here.
		Audio::FAlignedFloatBuffer& RecordedBuffer = MixerDevice->StopRecording(SubmixToRecord, ChannelCount, SampleRate);

		if (RecordedBuffer.Num() == 0)
		{
			UE_LOGF(LogAudioMixer, Warning, "No audio data. Did you call Start Recording Output? Audio is only recorded while the device renders, and a non-realtime device renders only when the engine ticks, so starting and stopping a recording without letting a frame pass (for example within one synchronous script) records nothing.");
			RaiseRecordingError(ScriptFunctionName, FString::Printf(
				TEXT("nothing was recorded from %s. Call StartRecordingOutput first, and let the engine tick before stopping: audio is recorded only as the device renders"),
				*GetRecordedSubmixName(SubmixToRecord)));
			return nullptr;
		}

		if (Audio::ArrayMaxAbsValue(RecordedBuffer) == 0.0f)
		{
			UE_LOGF(LogAudioMixer, Display, "The recorded output is silent (%d samples, all zero). Likely causes: the app focus volume muted a realtime device (see au.DisableAppVolume, or render with -NonRealtimeAudio), the game isn't ticking so non-UI sounds never started, or nothing was playing.", RecordedBuffer.Num());
		}

		// Pack output data into a TSampleBuffer and record out:
		RecordingData.Reset(new Audio::FAudioRecordingData());
		RecordingData->InputBuffer = Audio::TSampleBuffer<int16>(RecordedBuffer, ChannelCount, SampleRate);

		switch (ExportType)
		{
		case EAudioRecordingExportType::SoundWave:
		{
			USoundWave* ResultingSoundWave = RecordingData->Writer.SynchronouslyWriteSoundWave(RecordingData->InputBuffer, &Name, &Path);
			RecordingData.Reset();
			if (!ResultingSoundWave)
			{
				RaiseRecordingError(ScriptFunctionName, FString::Printf(TEXT("couldn't write Sound Wave '%s' in '%s'"), *Name, *Path));
			}
			return ResultingSoundWave;
		}
		case EAudioRecordingExportType::WavFile:
		{
			const bool bWriting = RecordingData->Writer.BeginWriteToWavFile(RecordingData->InputBuffer, Name, Path, [SubmixToRecord]()
			{
				if (SubmixToRecord && SubmixToRecord->OnSubmixRecordedFileDone.IsBound())
				{
					SubmixToRecord->OnSubmixRecordedFileDone.Broadcast(nullptr);
				}

				// I'm gonna try this, but I do not feel great about it.
				RecordingData.Reset();
			});
			// The callback only runs for a write that started.
			if (!bWriting)
			{
				RecordingData.Reset();
				RaiseRecordingError(ScriptFunctionName, FString::Printf(TEXT("couldn't write wav file '%s' in '%s'"), *Name, *Path));
			}
			break;
		}
		default:
			break;
		}
	}
	else
	{
		UE_LOGF(LogAudioMixer, Error, "Output recording is an audio mixer only feature.");
		RaiseRecordingError(ScriptFunctionName, FString::Printf(TEXT("'%s' has no audio device"), *GetNameSafe(WorldContextObject)));
	}

	return nullptr;
}

void UAudioMixerBlueprintLibrary::PauseRecordingOutput(const UObject* WorldContextObject, USoundSubmix* SubmixToPause)
{
	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		MixerDevice->PauseRecording(SubmixToPause);
	}
	else
	{
		UE_LOGF(LogAudioMixer, Error, "Output recording is an audio mixer only feature.");
	}
}

void UAudioMixerBlueprintLibrary::ResumeRecordingOutput(const UObject* WorldContextObject, USoundSubmix* SubmixToResume)
{
	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		MixerDevice->ResumeRecording(SubmixToResume);
	}
	else
	{
		UE_LOGF(LogAudioMixer, Error, "Output recording is an audio mixer only feature.");
	}
}

EAudioDeviceRenderMode UAudioMixerBlueprintLibrary::GetAudioDeviceRenderMode(const UObject* WorldContextObject)
{
	const FAudioDevice* AudioDevice = FAudioDeviceManager::GetAudioDeviceFromWorldContext(WorldContextObject);
	if (!AudioDevice)
	{
		UE::Audio::MixerBlueprintLibraryPrivate::RaiseError("GetAudioDeviceRenderMode",
			FString::Printf(TEXT("'%s' has no audio device"), *GetNameSafe(WorldContextObject)));
		return EAudioDeviceRenderMode::Realtime;
	}

	return static_cast<EAudioDeviceRenderMode>(AudioDevice->GetRenderMode());
}

void UAudioMixerBlueprintLibrary::StartAnalyzingOutput(const UObject* WorldContextObject, USoundSubmix* SubmixToAnalyze, EFFTSize FFTSize, EFFTPeakInterpolationMethod InterpolationMethod, EFFTWindowType WindowType, float HopSize, EAudioSpectrumType AudioSpectrumType)
{
	using namespace UE::Audio::MixerBlueprintLibraryPrivate;

	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		// A separate audio thread runs the start behind any queued registration, so the device checks it then and logs.
		if (IsInAudioThread() && !ValidateAnalyzedSubmix("StartAnalyzingOutput", *MixerDevice, SubmixToAnalyze))
		{
			return;
		}

		FSoundSpectrumAnalyzerSettings Settings = USoundSubmix::GetSpectrumAnalyzerSettings(FFTSize, InterpolationMethod, WindowType, HopSize, AudioSpectrumType);
		MixerDevice->StartSpectrumAnalysis(SubmixToAnalyze, Settings);
	}
	else
	{
		UE_LOGF(LogAudioMixer, Error, "Spectrum Analysis is an audio mixer only feature.");
	}
}

void UAudioMixerBlueprintLibrary::StopAnalyzingOutput(const UObject* WorldContextObject, USoundSubmix* SubmixToStopAnalyzing)
{
	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		MixerDevice->StopSpectrumAnalysis(SubmixToStopAnalyzing);
	}
	else
	{
		UE_LOGF(LogAudioMixer, Error, "Spectrum Analysis is an audio mixer only feature.");
	}
}

TArray<FSoundSubmixSpectralAnalysisBandSettings> UAudioMixerBlueprintLibrary::MakeMusicalSpectralAnalysisBandSettings(int32 InNumNotes, EMusicalNoteName InStartingMusicalNote, int32 InStartingOctave, int32 InAttackTimeMsec, int32 InReleaseTimeMsec)
{
	// Make values sane.
	InNumNotes = FMath::Clamp(InNumNotes, 0, 10000);
	InStartingOctave = FMath::Clamp(InStartingOctave, -1, 10);
	InAttackTimeMsec = FMath::Clamp(InAttackTimeMsec, 0, 10000);
	InReleaseTimeMsec = FMath::Clamp(InReleaseTimeMsec, 0, 10000);

	// Some assumptions here on what constitutes "music". 12 notes, equal temperament.
	const float BandsPerOctave = 12.f;
	// This QFactor makes the bandwidth equal to the difference in frequency between adjacent notes.
	const float QFactor = 1.f / (FMath::Pow(2.f, 1.f / BandsPerOctave) - 1.f);

	// Base note index off of A4 which we know to be 440 hz.
	// Make note relative to A
	int32 NoteIndex = static_cast<int32>(InStartingMusicalNote) - static_cast<int32>(EMusicalNoteName::A);
	// Make relative to 4th octave of A
	NoteIndex += 12 * (InStartingOctave - 4);

	const float StartingFrequency = 440.f * FMath::Pow(2.f, static_cast<float>(NoteIndex) / 12.f);


	TArray<FSoundSubmixSpectralAnalysisBandSettings> BandSettingsArray;
	for (int32 i = 0; i < InNumNotes; i++)
	{
		FSoundSubmixSpectralAnalysisBandSettings BandSettings;

		BandSettings.BandFrequency = Audio::FPseudoConstantQ::GetConstantQCenterFrequency(i, StartingFrequency, BandsPerOctave);

		BandSettings.QFactor = QFactor;
		BandSettings.AttackTimeMsec = InAttackTimeMsec;
		BandSettings.ReleaseTimeMsec = InReleaseTimeMsec;

		BandSettingsArray.Add(BandSettings);
	}

	return BandSettingsArray;
}

TArray<FSoundSubmixSpectralAnalysisBandSettings> UAudioMixerBlueprintLibrary::MakeFullSpectrumSpectralAnalysisBandSettings(int32 InNumBands, float InMinimumFrequency, float InMaximumFrequency, int32 InAttackTimeMsec, int32 InReleaseTimeMsec)
{
	// Make inputs sane.
	InNumBands = FMath::Clamp(InNumBands, 0, 10000);
	InMinimumFrequency = FMath::Clamp(InMinimumFrequency, 20.0f, 20000.0f);
	InMaximumFrequency = FMath::Clamp(InMaximumFrequency, InMinimumFrequency, 20000.0f);
	InAttackTimeMsec = FMath::Clamp(InAttackTimeMsec, 0, 10000);
	InReleaseTimeMsec = FMath::Clamp(InReleaseTimeMsec, 0, 10000);

	// Calculate CQT settings needed to space bands.
	const float NumOctaves = FMath::Loge(InMaximumFrequency / InMinimumFrequency) / FMath::Loge(2.f);
	const float BandsPerOctave = static_cast<float>(InNumBands) / FMath::Max(NumOctaves, 0.01f);
	const float QFactor = 1.f / (FMath::Pow(2.f, 1.f / FMath::Max(BandsPerOctave, 0.01f)) - 1.f);

	TArray<FSoundSubmixSpectralAnalysisBandSettings> BandSettingsArray;
	for (int32 i = 0; i < InNumBands; i++)
	{
		FSoundSubmixSpectralAnalysisBandSettings BandSettings;

		BandSettings.BandFrequency = Audio::FPseudoConstantQ::GetConstantQCenterFrequency(i, InMinimumFrequency, BandsPerOctave);

		BandSettings.QFactor = QFactor;
		BandSettings.AttackTimeMsec = InAttackTimeMsec;
		BandSettings.ReleaseTimeMsec = InReleaseTimeMsec;

		BandSettingsArray.Add(BandSettings);
	}

	return BandSettingsArray;
}

TArray<FSoundSubmixSpectralAnalysisBandSettings> UAudioMixerBlueprintLibrary::MakePresetSpectralAnalysisBandSettings(EAudioSpectrumBandPresetType InBandPresetType, int32 InNumBands, int32 InAttackTimeMsec, int32 InReleaseTimeMsec)
{
	float MinimumFrequency = 20.f;
	float MaximumFrequency = 20000.f;

	// Likely all these are debatable. What we are shooting for is the most active frequency
	// ranges, so when an instrument plays a significant amount of spectral energy from that
	// instrument will show up in the frequency range. 
	switch (InBandPresetType)
	{
		case EAudioSpectrumBandPresetType::KickDrum:
			MinimumFrequency = 40.f;
			MaximumFrequency = 100.f;
			break;

		case EAudioSpectrumBandPresetType::SnareDrum:
			MinimumFrequency = 150.f;
			MaximumFrequency = 4500.f;
			break;

		case EAudioSpectrumBandPresetType::Voice:
			MinimumFrequency = 300.f;
			MaximumFrequency = 3000.f;
			break;

		case EAudioSpectrumBandPresetType::Cymbals:
			MinimumFrequency = 6000.f;
			MaximumFrequency = 16000.f;
			break;

		// More presets can be added. The possibilities are endless.
	}

	return MakeFullSpectrumSpectralAnalysisBandSettings(InNumBands, MinimumFrequency, MaximumFrequency, InAttackTimeMsec, InReleaseTimeMsec);
}

void UAudioMixerBlueprintLibrary::GetMagnitudeForFrequencies(const UObject* WorldContextObject, const TArray<float>& Frequencies, TArray<float>& Magnitudes, USoundSubmix* SubmixToAnalyze /*= nullptr*/)
{
	using namespace UE::Audio::MixerBlueprintLibraryPrivate;

	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		if (ValidateAnalyzedSubmix("GetMagnitudeForFrequencies", *MixerDevice, SubmixToAnalyze))
		{
			MixerDevice->GetMagnitudesForFrequencies(SubmixToAnalyze, Frequencies, Magnitudes);
		}
	}
	else
	{
		UE_LOGF(LogAudioMixer, Error, "Getting magnitude for frequencies is an audio mixer only feature.");
	}
}

void UAudioMixerBlueprintLibrary::GetPhaseForFrequencies(const UObject* WorldContextObject, const TArray<float>& Frequencies, TArray<float>& Phases, USoundSubmix* SubmixToAnalyze /*= nullptr*/)
{
	using namespace UE::Audio::MixerBlueprintLibraryPrivate;

	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		if (ValidateAnalyzedSubmix("GetPhaseForFrequencies", *MixerDevice, SubmixToAnalyze))
		{
			MixerDevice->GetPhasesForFrequencies(SubmixToAnalyze, Frequencies, Phases);
		}
	}
	else
	{
		UE_LOGF(LogAudioMixer, Error, "Getting phase for frequencies is an audio mixer only feature.");
	}
}

void UAudioMixerBlueprintLibrary::AddSourceEffectToPresetChain(const UObject* WorldContextObject, USoundEffectSourcePresetChain* PresetChain, FSourceEffectChainEntry Entry)
{
	if (!PresetChain)
	{
		UE_LOGF(LogAudioMixer, Warning, "AddSourceEffectToPresetChain was passed invalid preset chain");
		return;
	}

	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		TArray<FSourceEffectChainEntry> Chain;

		uint32 PresetChainId = PresetChain->GetUniqueID();

		if (!MixerDevice->GetCurrentSourceEffectChain(PresetChainId, Chain))
		{
			Chain = PresetChain->Chain;
		}

		Chain.Add(Entry);
		MixerDevice->UpdateSourceEffectChain(PresetChainId, Chain, PresetChain->bPlayEffectChainTails);
	}
}

void UAudioMixerBlueprintLibrary::RemoveSourceEffectFromPresetChain(const UObject* WorldContextObject, USoundEffectSourcePresetChain* PresetChain, int32 EntryIndex)
{
	if (!PresetChain)
	{
		UE_LOGF(LogAudioMixer, Warning, "RemoveSourceEffectFromPresetChain was passed invalid preset chain");
		return;
	}

	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		TArray<FSourceEffectChainEntry> Chain;

		uint32 PresetChainId = PresetChain->GetUniqueID();

		if (!MixerDevice->GetCurrentSourceEffectChain(PresetChainId, Chain))
		{
			Chain = PresetChain->Chain;
		}

		if (EntryIndex >= 0 && EntryIndex < Chain.Num())
		{
			Chain.RemoveAt(EntryIndex);
			MixerDevice->UpdateSourceEffectChain(PresetChainId, Chain, PresetChain->bPlayEffectChainTails);
		}
	}

}

void UAudioMixerBlueprintLibrary::SetBypassSourceEffectChainEntry(const UObject* WorldContextObject, USoundEffectSourcePresetChain* PresetChain, int32 EntryIndex, bool bBypassed)
{
	if (!PresetChain)
	{
		UE_LOGF(LogAudioMixer, Warning, "SetBypassSourceEffectChainEntry was passed invalid preset chain");
		return;
	}

	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		TArray<FSourceEffectChainEntry> Chain;

		uint32 PresetChainId = PresetChain->GetUniqueID();

		if (!MixerDevice->GetCurrentSourceEffectChain(PresetChainId, Chain))
		{
			Chain = PresetChain->Chain;
		}

		if (EntryIndex >= 0 && EntryIndex < Chain.Num())
		{
			Chain[EntryIndex].bBypass = bBypassed;
			MixerDevice->UpdateSourceEffectChain(PresetChainId, Chain, PresetChain->bPlayEffectChainTails);
		}
	}
}

int32 UAudioMixerBlueprintLibrary::GetNumberOfEntriesInSourceEffectChain(const UObject* WorldContextObject, USoundEffectSourcePresetChain* PresetChain)
{
	if (!PresetChain)
	{
		UE_LOGF(LogAudioMixer, Warning, "GetNumberOfEntriesInSourceEffectChain was passed invalid preset chain");
		return 0;
	}

	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		TArray<FSourceEffectChainEntry> Chain;

		uint32 PresetChainId = PresetChain->GetUniqueID();

		if (!MixerDevice->GetCurrentSourceEffectChain(PresetChainId, Chain))
		{
			return PresetChain->Chain.Num();
		}

		return Chain.Num();
	}

	return 0;
}

void UAudioMixerBlueprintLibrary::PrimeSoundForPlayback(USoundWave* SoundWave, const FOnSoundLoadComplete OnLoadCompletion)
{
	if (!SoundWave)
	{
		UE_LOGF(LogAudioMixer, Warning, "Prime Sound For Playback called with a null SoundWave pointer.");
		OnLoadCompletion.ExecuteIfBound(SoundWave, true);

		return;
	}

	TSharedRef<const FSoundWaveProxy> SoundWaveProxy = SoundWave->GetSoundWaveProxy();

	IStreamingManager::Get().GetAudioStreamingManager().RequestChunk(SoundWaveProxy->GetSoundWaveDataRef(), 1, [OnLoadCompletion, SoundWave](EAudioChunkLoadResult InResult)
	{
		AsyncTask(ENamedThreads::GameThread, [OnLoadCompletion, SoundWave, InResult]() {
			if (InResult == EAudioChunkLoadResult::Completed || InResult == EAudioChunkLoadResult::AlreadyLoaded)
			{
				OnLoadCompletion.ExecuteIfBound(SoundWave, false);
			}
			else
			{
				OnLoadCompletion.ExecuteIfBound(SoundWave, true);
			}
		});
	});
}

void UAudioMixerBlueprintLibrary::PrimeSoundCueForPlayback(USoundCue* SoundCue)
{
	if (SoundCue)
	{
		SoundCue->PrimeSoundCue();
	}
}

float UAudioMixerBlueprintLibrary::TrimAudioCache(float InMegabytesToFree)
{
	uint64 NumBytesToFree = (uint64) (((double)InMegabytesToFree) * 1024.0 * 1024.0);
	uint64 NumBytesFreed = IStreamingManager::Get().GetAudioStreamingManager().TrimMemory(NumBytesToFree);
	return (float)(((double) NumBytesFreed / 1024) / 1024.0);
}

void UAudioMixerBlueprintLibrary::StartAudioBus(const UObject* WorldContextObject, UAudioBus* AudioBus)
{
	if (!AudioBus)
	{
		UE_LOGF(LogAudioMixer, Error, "Start Audio Bus called with an invalid Audio Bus.");
		return;
	}
	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		uint32 AudioBusId = AudioBus->GetUniqueID();
		int32 NumChannels = (int32)AudioBus->AudioBusChannels + 1;

		UAudioBusSubsystem* AudioBusSubsystem = MixerDevice->GetSubsystem<UAudioBusSubsystem>();
		check(AudioBusSubsystem);
		AudioBusSubsystem->StartAudioBus(Audio::FAudioBusKey(AudioBusId), AudioBus->GetPathName(), NumChannels, false);
	}
	else
	{
		UE_LOGF(LogAudioMixer, Error, "Audio buses are an audio mixer only feature. Please run the game with audio mixer enabled for this feature.");
	}
}

void UAudioMixerBlueprintLibrary::StopAudioBus(const UObject* WorldContextObject, UAudioBus* AudioBus)
{
	if (!AudioBus)
	{
		UE_LOGF(LogAudioMixer, Error, "Stop Audio Bus called with an invalid Audio Bus.");
		return;
	}
	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		uint32 AudioBusId = AudioBus->GetUniqueID();
		UAudioBusSubsystem* AudioBusSubsystem = MixerDevice->GetSubsystem<UAudioBusSubsystem>();
		check(AudioBusSubsystem);
		AudioBusSubsystem->StopAudioBus(Audio::FAudioBusKey(AudioBusId));
	}
	else
	{
		UE_LOGF(LogAudioMixer, Error, "Audio buses are an audio mixer only feature. Please run the game with audio mixer enabled for this feature.");
	}
}

bool UAudioMixerBlueprintLibrary::IsAudioBusActive(const UObject* WorldContextObject, UAudioBus* AudioBus)
{
	if (!AudioBus)
	{
		UE_LOGF(LogAudioMixer, Error, "Is Audio Bus Active called with an invalid Audio Bus.");
		return false;
	}
	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		uint32 AudioBusId = AudioBus->GetUniqueID(); 
		UAudioBusSubsystem* AudioBusSubsystem = MixerDevice->GetSubsystem<UAudioBusSubsystem>();
		check(AudioBusSubsystem);
		return AudioBusSubsystem->IsAudioBusActive(Audio::FAudioBusKey(AudioBusId));
	}
	else
	{
		UE_LOGF(LogAudioMixer, Error, "Audio buses are an audio mixer only feature. Please run the game with audio mixer enabled for this feature.");
		return false;
	}
}

void UAudioMixerBlueprintLibrary::RegisterAudioBusToSubmix(const UObject* WorldContextObject, USoundSubmix* SoundSubmix, UAudioBus* AudioBus)
{
	if (!SoundSubmix)
	{
		UE_LOGF(LogAudioMixer, Error, "RegisterAudioBusToSubmix called with an invalid Submix.");
		return;
	}

	if (!AudioBus)
	{
		UE_LOGF(LogAudioMixer, Error, "RegisterAudioBusToSubmix called with an invalid Audio Bus.");
		return;
	}

	if (!IsInAudioThread())
	{
		//Send this over to the audio thread, with the same settings
		FAudioThread::RunCommandOnAudioThread([WorldContextObject, SoundSubmix, AudioBus]()
		{
			RegisterAudioBusToSubmix(WorldContextObject, SoundSubmix, AudioBus);
		});

		return;
	}

	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		UAudioBusSubsystem* AudioBusSubsystem = MixerDevice->GetSubsystem<UAudioBusSubsystem>();
		check(AudioBusSubsystem);
		AudioBusSubsystem->RegisterAudioBusToSubmix(*SoundSubmix, *AudioBus);
	}
	else
	{
		UE_LOGF(LogAudioMixer, Error, "Audio mixer device not found.");
	}
}

void UAudioMixerBlueprintLibrary::UnregisterAudioBusFromSubmix(const UObject* WorldContextObject, USoundSubmix* SoundSubmix, UAudioBus* AudioBus)
{
	if (!SoundSubmix)
	{
		UE_LOGF(LogAudioMixer, Error, "UnregisterAudioBusToSubmix called with an invalid Submix.");
		return;
	}

	if (!AudioBus)
	{
		UE_LOGF(LogAudioMixer, Error, "UnregisterAudioBusToSubmix called with an invalid Audio Bus.");
		return;
	}

	if (!IsInAudioThread())
	{
		//Send this over to the audio thread, with the same settings
		FAudioThread::RunCommandOnAudioThread([WorldContextObject, SoundSubmix, AudioBus]()
		{
			UnregisterAudioBusFromSubmix(WorldContextObject, SoundSubmix, AudioBus);
		});

		return;
	}

	if (Audio::FMixerDevice* MixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject))
	{
		// Unregistering never needed the subsystem before, so don't assert on one that isn't created, as on a dedicated server.
		if (UAudioBusSubsystem* AudioBusSubsystem = MixerDevice->GetSubsystem<UAudioBusSubsystem>())
		{
			AudioBusSubsystem->UnregisterAudioBusFromSubmix(*SoundSubmix, *AudioBus);
		}
	}
	else
	{
		UE_LOGF(LogAudioMixer, Error, "Audio mixer device not found.");
	}
}

void UAudioMixerBlueprintLibrary::GetAvailableAudioOutputDevices(const UObject* WorldContextObject, const FOnAudioOutputDevicesObtained& OnObtainDevicesEvent)
{
	if (!OnObtainDevicesEvent.IsBound())
	{
		return;
	}

	if (!IsInAudioThread())
	{
		//Send this over to the audio thread, with the same settings
		FAudioThread::RunCommandOnAudioThread([WorldContextObject, OnObtainDevicesEvent]()
		{
			GetAvailableAudioOutputDevices(WorldContextObject, OnObtainDevicesEvent);
		}); 

		return;
	}

	TArray<FAudioOutputDeviceInfo> OutputDeviceInfos; //The array of audio device info to return

	Audio::FMixerDevice* AudioMixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject);
	if (Audio::IAudioMixerPlatformInterface* MixerPlatform = AudioMixerDevice ? AudioMixerDevice->GetAudioMixerPlatform() : nullptr)
	{
		if (Audio::IAudioPlatformDeviceInfoCache* DeviceInfoCache = MixerPlatform->GetDeviceInfoCache())
		{
			TArray<Audio::FAudioPlatformDeviceInfo> AllDevices = DeviceInfoCache->GetAllActiveOutputDevices();
			Algo::Transform(AllDevices, OutputDeviceInfos, [](auto& i) -> FAudioOutputDeviceInfo { return { i }; });
		}
		else
		{
			uint32 NumOutputDevices = 0;
			MixerPlatform->GetNumOutputDevices(NumOutputDevices);
			OutputDeviceInfos.Reserve(NumOutputDevices);

			for (uint32 i = 0; i < NumOutputDevices; ++i)
			{
				Audio::FAudioPlatformDeviceInfo DeviceInfo;
				MixerPlatform->GetOutputDeviceInfo(i, DeviceInfo);
				OutputDeviceInfos.Emplace(DeviceInfo);
			}
		}

		UE::Audio::OutputDevicePrivate::MarkCurrentOutputDevice(OutputDeviceInfos, MixerPlatform->GetPlatformDeviceInfo().DeviceId);
	}
	else
	{
		UE_LOGF(LogAudioMixer, Warning, "GetAvailableAudioOutputDevices: no audio mixer device for the world context, reporting no devices.");
	}

	//Send data through delegate on game thread
	FAudioThread::RunCommandOnGameThread([OnObtainDevicesEvent, OutputDeviceInfos]()
	{
		OnObtainDevicesEvent.ExecuteIfBound(OutputDeviceInfos);
	});
}

void UAudioMixerBlueprintLibrary::GetCurrentAudioOutputDeviceName(const UObject* WorldContextObject, const FOnMainAudioOutputDeviceObtained& OnObtainCurrentDeviceEvent)
{
	if (!OnObtainCurrentDeviceEvent.IsBound())
	{
		return;
	}

	if (!IsInAudioThread())
	{
		//Send this over to the audio thread, with the same settings
		FAudioThread::RunCommandOnAudioThread([WorldContextObject, OnObtainCurrentDeviceEvent]()
		{
			GetCurrentAudioOutputDeviceName(WorldContextObject, OnObtainCurrentDeviceEvent);
		});

		return;
	}

	Audio::FMixerDevice* AudioMixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject);
	Audio::IAudioMixerPlatformInterface* MixerPlatform = AudioMixerDevice ? AudioMixerDevice->GetAudioMixerPlatform() : nullptr;
	UE_CLOGF(!MixerPlatform, LogAudioMixer, Warning, "GetCurrentAudioOutputDeviceName: no audio mixer device for the world context, reporting an empty name.");

	// Callers wait on this event, so it fires even when there's no device to ask.
	FString CurrentDeviceName = MixerPlatform ? MixerPlatform->GetCurrentDeviceName() : FString();
	FAudioThread::RunCommandOnGameThread([OnObtainCurrentDeviceEvent, CurrentDeviceName = MoveTemp(CurrentDeviceName)]()
	{
		OnObtainCurrentDeviceEvent.ExecuteIfBound(CurrentDeviceName);
	});
}

void UAudioMixerBlueprintLibrary::SwapAudioOutputDevice(const UObject* WorldContextObject, const FString& NewDeviceId, const FOnCompletedDeviceSwap& OnCompletedDeviceSwap)
{
	if (!OnCompletedDeviceSwap.IsBound())
	{
		return;
	}

	if (!IsInAudioThread())
	{
		//Send this over to the audio thread, with the same settings
		FAudioThread::RunCommandOnAudioThread([WorldContextObject, NewDeviceId, OnCompletedDeviceSwap]()
		{
			SwapAudioOutputDevice(WorldContextObject, NewDeviceId, OnCompletedDeviceSwap);
		});

		return;
	}

	using namespace UE::Audio::OutputDevicePrivate;

	Audio::FMixerDevice* AudioMixerDevice = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(WorldContextObject);
	Audio::IAudioMixerPlatformInterface* MixerPlatform = AudioMixerDevice ? AudioMixerDevice->GetAudioMixerPlatform() : nullptr;
	if (!MixerPlatform)
	{
		UE_LOGF(LogAudioMixer, Warning, "SwapAudioOutputDevice: no audio mixer device for the world context, can't swap to '%ls'.", *NewDeviceId);
		ReportDeviceSwapResult(OnCompletedDeviceSwap, NewDeviceId, FString(), ESwapAudioOutputDeviceResultState::Failure);
		return;
	}

	const FString PreviousDeviceId = MixerPlatform->GetPlatformDeviceInfo().DeviceId;
	TOptional<TArray<FString>> AcceptedDeviceIds = ResolveAcceptedDeviceIds(*MixerPlatform, NewDeviceId);
	if (!AcceptedDeviceIds.IsSet())
	{
		UE_LOGF(LogAudioMixer, Warning, "SwapAudioOutputDevice: '%ls' isn't an active output device.", *NewDeviceId);
		ReportDeviceSwapResult(OnCompletedDeviceSwap, NewDeviceId, PreviousDeviceId, ESwapAudioOutputDeviceResultState::Failure);
		return;
	}

	if (!MixerPlatform->RequestDeviceSwap(NewDeviceId, /*force*/ false, TEXT("UAudioMixerBlueprintLibrary::SwapAudioOutputDevice")))
	{
		UE_LOGF(LogAudioMixer, Warning, "SwapAudioOutputDevice: the %ls audio backend refused the swap to '%ls' (unsupported, not initialized, or another swap is running).",
			*MixerPlatform->GetPlatformApi(), *NewDeviceId);
		ReportDeviceSwapResult(OnCompletedDeviceSwap, NewDeviceId, PreviousDeviceId, ESwapAudioOutputDeviceResultState::Failure);
		return;
	}

	TSharedRef<FPendingDeviceSwap> PendingSwap = MakeShared<FPendingDeviceSwap>();
	PendingSwap->AudioDeviceId = AudioMixerDevice->DeviceID;
	PendingSwap->RequestedDeviceId = NewDeviceId;
	PendingSwap->AcceptedDeviceIds = MoveTemp(*AcceptedDeviceIds);
	PendingSwap->OnCompletedDeviceSwap = OnCompletedDeviceSwap;
	PendingSwap->TimeoutTime = FPlatformTime::Seconds() + DeviceSwapTimeoutSeconds;
	FAudioThread::RunCommandOnGameThread([PendingSwap]()
	{
		WaitForDeviceSwap(PendingSwap);
	});
}
