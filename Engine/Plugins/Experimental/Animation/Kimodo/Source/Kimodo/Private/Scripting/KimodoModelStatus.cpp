// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Scripting/KimodoModelStatus.h"

#include "AnimGenOfflineScriptingSubsystem.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Dom/JsonValue.h"
#include "KimodoSettings.h"
#include "Scripting/AnimGenOfflineScriptingUtils.h"
#include "UObject/Class.h"

namespace UE::Kimodo::Scripting
{
	namespace ModelStatusFields
	{
		const TCHAR* const ModelDevice = TEXT("model_device");
		const TCHAR* const TextEncoderDevice = TEXT("text_encoder_device");
		const TCHAR* const TextEncoderStorage = TEXT("text_encoder_storage");
		const TCHAR* const TextEncoderPrecision = TEXT("text_encoder_precision");
		const TCHAR* const CudaDevice = TEXT("cuda");
		const TCHAR* const CpuDevice = TEXT("cpu");
		const TCHAR* const VideoMemoryStorage = TEXT("vram");
		const TCHAR* const SystemMemoryStorage = TEXT("system_ram");

		// What a field holds when the worker could not read the fact off the loaded objects. It is never the configured value.
		const TCHAR* const Unknown = TEXT("unknown");
	}

	void AddConfiguredModelJson(const UKimodoSettings& Settings, FJsonObject& Target)
	{
		using namespace ModelStatusFields;

		const EKimodoTextEncoderPlacement EncoderPlacement = Settings.GetEffectiveTextEncoderPlacement();
		const bool bEncodesOnCpu = EncoderPlacement == EKimodoTextEncoderPlacement::Cpu;
		const UEnum* PlacementEnum = StaticEnum<EKimodoTextEncoderPlacement>();
		Target.SetStringField(ModelDevice, Settings.ModelPlacement == EKimodoModelPlacement::Cpu ? CpuDevice : CudaDevice);
		Target.SetStringField(TEXT("text_encoder_placement"), PlacementEnum ? PlacementEnum->GetNameStringByValue(static_cast<int64>(EncoderPlacement)) : FString());
		Target.SetStringField(TextEncoderDevice, bEncodesOnCpu ? CpuDevice : CudaDevice);
		Target.SetStringField(TextEncoderStorage, EncoderPlacement == EKimodoTextEncoderPlacement::Gpu ? VideoMemoryStorage : SystemMemoryStorage);
		Target.SetStringField(TextEncoderPrecision, UKimodoSettings::GetTextEncoderPrecisionToken(Settings.TextEncoderPrecision));
		Target.SetNumberField(TEXT("text_encoder_footprint_gb"),
			static_cast<double>(UKimodoSettings::GetTextEncoderFootprintGB(Settings.TextEncoderPrecision, bEncodesOnCpu)));
		Target.SetNumberField(TEXT("idle_unload_seconds"), Settings.GetIdleUnloadSeconds());
	}

	// What the worker holds, decoded from the detail flags it published with the loaded state.
	static TSharedRef<FJsonObject> MakeLoadedModelJson(EKimodoModelDetailFlags DetailFlags)
	{
		using namespace ModelStatusFields;

		const bool bEncoderLoaded = EnumHasAnyFlags(DetailFlags, EKimodoModelDetailFlags::TextEncoderLoaded);
		const bool bEncoderOnGpu = EnumHasAnyFlags(DetailFlags, EKimodoModelDetailFlags::TextEncoderOnGpu);
		const bool bEncoderParked = EnumHasAnyFlags(DetailFlags, EKimodoModelDetailFlags::TextEncoderParked);
		const bool bPlacementUnknown = EnumHasAnyFlags(DetailFlags, EKimodoModelDetailFlags::TextEncoderPlacementUnknown);
		const TSharedRef<FJsonObject> Loaded = MakeShared<FJsonObject>();
		if (EnumHasAnyFlags(DetailFlags, EKimodoModelDetailFlags::ModelDeviceUnknown))
		{
			Loaded->SetStringField(ModelDevice, Unknown);
		}
		else
		{
			Loaded->SetStringField(ModelDevice, EnumHasAnyFlags(DetailFlags, EKimodoModelDetailFlags::ModelOnGpu) ? CudaDevice : CpuDevice);
		}
		Loaded->SetBoolField(TEXT("text_encoder_loaded"), bEncoderLoaded);
		if (!bEncoderLoaded)
		{
			Loaded->SetBoolField(TEXT("text_encoder_parked"), false);
			Loaded->SetField(TextEncoderDevice, MakeShared<FJsonValueNull>());
			Loaded->SetField(TextEncoderStorage, MakeShared<FJsonValueNull>());
			Loaded->SetField(TextEncoderPrecision, MakeShared<FJsonValueNull>());
			return Loaded;
		}

		// Where the weights rest was read off their tensors. Unknown means that read failed, so nothing is claimed about it.
		if (bPlacementUnknown)
		{
			Loaded->SetField(TEXT("text_encoder_parked"), MakeShared<FJsonValueNull>());
			Loaded->SetStringField(TextEncoderDevice, Unknown);
			Loaded->SetStringField(TextEncoderStorage, Unknown);
		}
		else
		{
			Loaded->SetBoolField(TEXT("text_encoder_parked"), bEncoderParked);
			Loaded->SetStringField(TextEncoderDevice, bEncoderOnGpu ? CudaDevice : CpuDevice);
			Loaded->SetStringField(TextEncoderStorage, bEncoderOnGpu && !bEncoderParked ? VideoMemoryStorage : SystemMemoryStorage);
		}
		if (EnumHasAnyFlags(DetailFlags, EKimodoModelDetailFlags::TextEncoderPrecisionUnknown))
		{
			Loaded->SetStringField(TextEncoderPrecision, Unknown);
		}
		else
		{
			Loaded->SetStringField(TextEncoderPrecision, EnumHasAnyFlags(DetailFlags, EKimodoModelDetailFlags::TextEncoderNf4) ? TEXT("nf4") : TEXT("full"));
		}
		return Loaded;
	}

	// What the text encoder did for the last generation request, as the worker recorded it where it encodes. Null without a record.
	static TSharedRef<FJsonValue> MakeLastRequestJson(EKimodoModelDetailFlags DetailFlags)
	{
		using namespace ModelStatusFields;

		if (!EnumHasAnyFlags(DetailFlags, EKimodoModelDetailFlags::LastRequestEncodedPrompts))
		{
			return MakeShared<FJsonValueNull>();
		}
		const bool bRanTextEncoder = EnumHasAnyFlags(DetailFlags, EKimodoModelDetailFlags::LastRequestRanTextEncoder);
		const TSharedRef<FJsonObject> LastRequest = MakeShared<FJsonObject>();
		LastRequest->SetBoolField(TEXT("text_encoder_ran"), bRanTextEncoder);
		if (bRanTextEncoder && EnumHasAnyFlags(DetailFlags, EKimodoModelDetailFlags::LastRequestDeviceUnknown))
		{
			LastRequest->SetStringField(TEXT("text_encoder_ran_on"), Unknown);
		}
		else if (bRanTextEncoder)
		{
			LastRequest->SetStringField(TEXT("text_encoder_ran_on"), EnumHasAnyFlags(DetailFlags, EKimodoModelDetailFlags::LastRequestTextEncoderOnGpu) ? CudaDevice : CpuDevice);
		}
		else
		{
			LastRequest->SetField(TEXT("text_encoder_ran_on"), MakeShared<FJsonValueNull>());
		}
		LastRequest->SetBoolField(TEXT("prompts_from_encoding_cache"), EnumHasAnyFlags(DetailFlags, EKimodoModelDetailFlags::LastRequestUsedEncodingCache));
		return MakeShared<FJsonValueObject>(LastRequest);
	}

	TSharedRef<FJsonObject> MakeModelStatusJson(const FAnimGenOfflineWorkerStatus& WorkerStatus, const UKimodoSettings& Settings)
	{
		using namespace ModelStatusFields;

		const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		const TSharedRef<FJsonObject> Configured = MakeShared<FJsonObject>();
		AddConfiguredModelJson(Settings, *Configured);

		// A model only lives inside the worker process, so without a process nothing is loaded whatever was reported last.
		// A worker that was shut down and has not ended yet takes no work, so it counts as not running and holds no model.
		const bool bWorkerRuns = WorkerStatus.bIsRunning && !WorkerStatus.bIsExiting;
		const EAnimGenOfflineWorkerModelState ModelState = bWorkerRuns ? WorkerStatus.ModelState : EAnimGenOfflineWorkerModelState::NotLoaded;
		const bool bLoaded = ModelState == EAnimGenOfflineWorkerModelState::Loaded;

		const TCHAR* Reason = TEXT("The worker reports the model as loaded.");
		if (WorkerStatus.bIsExiting)
		{
			Reason = TEXT("The inference worker was shut down and its process is still exiting, so no model is available. The next generation starts a new worker and loads the model.");
		}
		else if (!WorkerStatus.bIsRunning)
		{
			Reason = TEXT("The inference worker is not running, so no model is in memory. The next generation starts the worker and loads the model.");
		}
		else if (ModelState == EAnimGenOfflineWorkerModelState::NotLoaded)
		{
			Reason = TEXT("The worker runs without a model. It has not loaded one yet, the idle unload dropped it, or the last load failed. The next generation loads it.");
		}
		else if (ModelState == EAnimGenOfflineWorkerModelState::Loading)
		{
			Reason = TEXT("The worker is loading the model. worker_status_text names the phase.");
		}
		else if (ModelState == EAnimGenOfflineWorkerModelState::NotReported)
		{
			Reason = TEXT("The worker runs but has not reported a model state. It is still starting, or it runs a worker script without model state reporting.");
		}

		Result->SetBoolField(TEXT("worker_running"), bWorkerRuns);
		Result->SetBoolField(TEXT("worker_exit_pending"), WorkerStatus.bIsExiting);
		Result->SetStringField(TEXT("worker_status"), WorkerStatus.Status);
		Result->SetStringField(TEXT("worker_status_text"), WorkerStatus.StatusText);
		Result->SetStringField(TEXT("worker_status_detail"), WorkerStatus.StatusDetail);
		Result->SetNumberField(TEXT("worker_progress"), WorkerStatus.Progress);
		Result->SetBoolField(TEXT("is_generating"), WorkerStatus.bIsGenerating);
		Result->SetStringField(TEXT("model_state"), LexToString(ModelState));
		if (ModelState == EAnimGenOfflineWorkerModelState::NotReported)
		{
			Result->SetField(TEXT("model_loaded"), MakeShared<FJsonValueNull>());
		}
		else
		{
			Result->SetBoolField(TEXT("model_loaded"), bLoaded);
		}
		Result->SetStringField(TEXT("model_state_reason"), Reason);
		Result->SetNumberField(TEXT("model_detail_flags"), bLoaded ? WorkerStatus.ModelDetailFlags : 0);

		// The loaded configuration is what the worker reported. Where it differs from the settings the worker fell back.
		TArray<FString> Differences;
		if (bLoaded)
		{
			const TSharedRef<FJsonObject> Loaded = MakeLoadedModelJson(static_cast<EKimodoModelDetailFlags>(WorkerStatus.ModelDetailFlags));
			const TCHAR* const ComparedFields[] = {ModelDevice, TextEncoderDevice, TextEncoderStorage, TextEncoderPrecision};
			Differences.Reserve(UE_ARRAY_COUNT(ComparedFields));
			FString LoadedValue;
			FString ConfiguredValue;
			for (const TCHAR* ComparedField : ComparedFields)
			{
				// A field without a loaded value belongs to a text encoder that is not in memory, which never matches settings that need one.
				if (!Configured->TryGetStringField(ComparedField, ConfiguredValue))
				{
					continue;
				}
				if (!Loaded->TryGetStringField(ComparedField, LoadedValue))
				{
					Differences.Add(FString::Printf(TEXT("%s has no value because the text encoder is not loaded, although the settings ask for %s"), ComparedField, *ConfiguredValue));
				}
				else if (LoadedValue.Equals(Unknown, ESearchCase::CaseSensitive))
				{
					Differences.Add(FString::Printf(TEXT("%s could not be read from the loaded model, the settings ask for %s"), ComparedField, *ConfiguredValue));
				}
				else if (!LoadedValue.Equals(ConfiguredValue, ESearchCase::CaseSensitive))
				{
					Differences.Add(FString::Printf(TEXT("%s is %s although the settings ask for %s"), ComparedField, *LoadedValue, *ConfiguredValue));
				}
			}
			Result->SetObjectField(TEXT("loaded"), Loaded);
			Result->SetBoolField(TEXT("settings_match"), Differences.IsEmpty());
			Result->SetField(TEXT("last_request"), MakeLastRequestJson(static_cast<EKimodoModelDetailFlags>(WorkerStatus.ModelDetailFlags)));
		}
		else
		{
			Result->SetField(TEXT("loaded"), MakeShared<FJsonValueNull>());
			Result->SetField(TEXT("settings_match"), MakeShared<FJsonValueNull>());
			Result->SetField(TEXT("last_request"), MakeShared<FJsonValueNull>());
		}
		Result->SetArrayField(TEXT("differences"), UE::AnimGenOffline::Scripting::MakeJsonStringArray(Differences));
		Result->SetObjectField(TEXT("configured"), Configured);
		Result->SetBoolField(TEXT("unload_when_idle"), Settings.bUnloadModelWhenIdle);
		Result->SetNumberField(TEXT("idle_unload_minutes"), Settings.IdleUnloadMinutes);

		// Informational only. The loaded state above never depends on it.
		if (bWorkerRuns)
		{
			Result->SetNumberField(TEXT("vram_bytes"), static_cast<double>(WorkerStatus.VideoMemoryBytes));
		}
		else
		{
			Result->SetField(TEXT("vram_bytes"), MakeShared<FJsonValueNull>());
		}
		return Result;
	}
}
