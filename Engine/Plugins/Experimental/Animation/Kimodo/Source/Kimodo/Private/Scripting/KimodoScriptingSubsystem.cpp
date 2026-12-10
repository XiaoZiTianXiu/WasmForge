// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "KimodoScriptingSubsystem.h"

#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineScriptingSubsystem.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Internationalization/Text.h"
#include "AnimGenOfflineGenerationJobData.h"
#include "AnimGenOfflineMovementSource.h"
#include "KimodoPoseGenerator.h"
#include "KimodoPoseGeneratorEditor.h"
#include "KimodoSettings.h"
#include "Misc/CString.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "Scripting/AnimGenOfflineScriptingUtils.h"
#include "Scripting/KimodoModelStatus.h"
#include "Scripting/KimodoScriptingTestSeams.h"
#include "Scripting/KimodoWorkerShutdown.h"
#include "Subsystems/SubsystemCollection.h"
#include "Templates/SharedPointer.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(KimodoScriptingSubsystem)

#define LOCTEXT_NAMESPACE "KimodoScriptingSubsystem"

namespace UE::Kimodo::Scripting
{
	const TCHAR* const SettingsField = TEXT("settings");

	// The scripting subsystem of AnimGenOffline, which holds the generic section, settings and worker functions.
	UAnimGenOfflineScriptingSubsystem* FindAnimGenOfflineScripting(FString& OutError)
	{
		UAnimGenOfflineScriptingSubsystem* Scripting = GEditor ? GEditor->GetEditorSubsystem<UAnimGenOfflineScriptingSubsystem>() : nullptr;
		if (!Scripting)
		{
			OutError = TEXT("the AnimGenOffline scripting subsystem is not available, which needs a running editor");
		}
		return Scripting;
	}

	// The Hugging Face token is a secret. Scripts can neither read nor set it.
	bool IsSecretSetting(const FProperty& Property)
	{
		return Property.HasMetaData(TEXT("PasswordField")) || Property.GetFName() == GET_MEMBER_NAME_CHECKED(UKimodoSettings, HuggingFaceToken);
	}

#if WITH_DEV_AUTOMATION_TESTS
	// The overrides a running test put in place, or null.
	const FTestOverrides* GTestOverrides = nullptr;

	FScopedTestOverrides::FScopedTestOverrides(const FTestOverrides& InOverrides)
		: PreviousOverrides(GTestOverrides)
	{
		GTestOverrides = &InOverrides;
	}

	FScopedTestOverrides::~FScopedTestOverrides()
	{
		GTestOverrides = PreviousOverrides;
	}
#endif

	// The settings object the tools act on: the user settings, or the object a running test put in their place.
	UKimodoSettings* GetSettingsObject()
	{
#if WITH_DEV_AUTOMATION_TESTS
		if (GTestOverrides && GTestOverrides->Settings.IsValid())
		{
			return GTestOverrides->Settings.Get();
		}
#endif
		return GetMutableDefault<UKimodoSettings>();
	}

	// True while SetSettings applies a change for which it has stopped the workers itself.
	bool bIsApplyingScriptedSettings = false;

	void ShutdownWorkersAndGenerations()
	{
#if WITH_DEV_AUTOMATION_TESTS
		if (GTestOverrides && GTestOverrides->ShutdownWorkers)
		{
			GTestOverrides->ShutdownWorkers();
			return;
		}
#endif
		// The generic shutdown empties the queue first, so no queued generation starts a worker again right away.
		UAnimGenOfflineScriptingSubsystem* Scripting = GEditor ? GEditor->GetEditorSubsystem<UAnimGenOfflineScriptingSubsystem>() : nullptr;
		if (Scripting)
		{
			Scripting->ShutdownWorkers();
			return;
		}
		UE::AnimGenOffline::FAnimGenOfflineModule::ShutdownWorkerProcess();
	}

	bool IsTestSettingsObject(const UKimodoSettings& Settings)
	{
#if WITH_DEV_AUTOMATION_TESTS
		return GTestOverrides && GTestOverrides->Settings.Get() == &Settings;
#else
		return false;
#endif
	}

	bool IsApplyingScriptedSettings()
	{
		return bIsApplyingScriptedSettings;
	}

	// How long the cache clear waits for a worker that was shut down and whose process has not ended yet.
	double GetWorkerExitWaitSeconds()
	{
#if WITH_DEV_AUTOMATION_TESTS
		if (GTestOverrides && GTestOverrides->WorkerExitWaitSeconds >= 0.0)
		{
			return GTestOverrides->WorkerExitWaitSeconds;
		}
#endif
		constexpr double WorkerExitWaitSeconds = 10.0;
		return WorkerExitWaitSeconds;
	}

	// Whether the config file the settings save to can be written. Check this before anything is changed or stopped.
	bool IsSettingsWritable(const UKimodoSettings& Settings, FString& OutError)
	{
#if WITH_DEV_AUTOMATION_TESTS
		if (GTestOverrides && GTestOverrides->Settings.Get() == &Settings)
		{
			return true;
		}
#endif
		return UE::AnimGenOffline::Scripting::IsSettingsConfigWritable(&Settings, OutError);
	}

	// Saves the settings to the user config, or to the config file a running test named for its own settings object.
	bool SaveSettings(UKimodoSettings& Settings, FString& OutError)
	{
#if WITH_DEV_AUTOMATION_TESTS
		if (GTestOverrides && GTestOverrides->Settings.Get() == &Settings)
		{
			// The values of a test object must never be copied onto the user settings, which a plain save of an instance does.
			Settings.SaveConfig(CPF_Config, *GTestOverrides->SettingsConfigFilename, GConfig, false);
			return true;
		}
#endif
		return UE::AnimGenOffline::Scripting::SaveSettingsConfig(&Settings, OutError);
	}

	// A transient copy of the settings. A change can be tried on it without saving anything and without stopping a worker.
	UKimodoSettings* MakeSettingsCopy(const UKimodoSettings& Source)
	{
		UKimodoSettings* Copy = NewObject<UKimodoSettings>(GetTransientPackage());
		if (!Copy)
		{
			return nullptr;
		}
		for (TFieldIterator<FProperty> PropertyIt(Source.GetClass()); PropertyIt; ++PropertyIt)
		{
			const FProperty* Property = *PropertyIt;
			if (Property && Property->HasAnyPropertyFlags(CPF_Config))
			{
				Property->CopyCompleteValue_InContainer(Copy, &Source);
			}
		}
		return Copy;
	}

	TSharedRef<FJsonObject> MakeSettingsJson(const UKimodoSettings* Settings)
	{
		using namespace UE::AnimGenOffline::Scripting;

		const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		const TSharedRef<FJsonObject> Values = MakeShared<FJsonObject>();
		const TSharedRef<FJsonObject> Configured = MakeShared<FJsonObject>();
		const TSharedRef<FJsonObject> Info = MakeShared<FJsonObject>();
		if (Settings)
		{
			for (TFieldIterator<FProperty> PropertyIt(Settings->GetClass()); PropertyIt; ++PropertyIt)
			{
				const FProperty* Property = *PropertyIt;
				if (!Property || !IsScriptableProperty(Property, Settings, CPF_Config))
				{
					continue;
				}
				if (IsSecretSetting(*Property))
				{
					// A secret is described here by hand, so its value never reaches a generic export helper.
					const TSharedRef<FJsonObject> SecretInfo = MakeShared<FJsonObject>();
					SecretInfo->SetStringField(TEXT("display_name"), Property->GetDisplayNameText().ToString());
					SecretInfo->SetStringField(TEXT("tooltip"), Property->GetToolTipText().ToString());
					SecretInfo->SetBoolField(TEXT("is_secret"), true);
					Info->SetObjectField(Property->GetName(), SecretInfo);
					continue;
				}
				Info->SetObjectField(Property->GetName(), DescribePropertyToJson(Property, Settings));
				Values->SetField(Property->GetName(), ExportPropertyToJson(Property, Settings));
			}
			AddConfiguredModelJson(*Settings, *Configured);
		}
		Result->SetObjectField(SettingsField, Values);
		Result->SetBoolField(TEXT("hugging_face_token_set"), Settings && !Settings->HuggingFaceToken.TrimStartAndEnd().IsEmpty());
		Result->SetObjectField(TEXT("configured"), Configured);
		Result->SetObjectField(TEXT("info"), Info);
		return Result;
	}

	// A name a caller passed, cut to a length that is safe to put into an error text.
	FString MakeQuotableName(const TCHAR* Name)
	{
		constexpr int32 MaxNumQuotedCharacters = 120;
		return FString(Name).Left(MaxNumQuotedCharacters);
	}

	// The name of the first secret setting the values name, or an empty text. Names are compared like property names, without case.
	FString FindSecretSettingName(const UKimodoSettings& Settings, const FJsonObject& Values)
	{
		for (TFieldIterator<FProperty> PropertyIt(Settings.GetClass()); PropertyIt; ++PropertyIt)
		{
			const FProperty* Property = *PropertyIt;
			if (!Property || !IsSecretSetting(*Property))
			{
				continue;
			}
			const FString PropertyName = Property->GetName();
			for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : Values.Values)
			{
				if (FCString::Stricmp(*PropertyName, *Pair.Key) == 0)
				{
					return PropertyName;
				}
			}
		}
		return FString();
	}

	// The first name in Values that is no setting a script can set, or an empty text. OutValidNames receives the settings a script can set.
	FString FindUnknownSettingName(const UKimodoSettings& Settings, const FJsonObject& Values, TArray<FString>& OutValidNames)
	{
		OutValidNames.Reset();
		for (TFieldIterator<FProperty> PropertyIt(Settings.GetClass()); PropertyIt; ++PropertyIt)
		{
			const FProperty* Property = *PropertyIt;
			if (Property && UE::AnimGenOffline::Scripting::IsScriptableProperty(Property, &Settings, CPF_Config) && !IsSecretSetting(*Property))
			{
				OutValidNames.Add(Property->GetName());
			}
		}
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : Values.Values)
		{
			const TCHAR* Name = *Pair.Key;
			const bool bIsKnown = OutValidNames.ContainsByPredicate([Name](const FString& ValidName)
				{
					return FCString::Stricmp(*ValidName, Name) == 0;
				});
			if (!bIsKnown)
			{
				return MakeQuotableName(Name);
			}
		}
		return FString();
	}

	// The first key next to the settings object that is no field a settings result carries, or an empty text. Such a value would be ignored.
	FString FindValueNextToSettings(const FJsonObject& SettingsResult)
	{
		const TCHAR* const ResultFields[] = {SettingsField, TEXT("hugging_face_token_set"), TEXT("configured"), TEXT("info"), TEXT("changed"),
			TEXT("clamped"), TEXT("idle_settings_sent_to_worker"), TEXT("idle_settings_pending"), TEXT("worker_was_running"), TEXT("worker_shut_down"),
			TEXT("worker_exit_pending"), TEXT("workers_stopped"), TEXT("generation_canceled"), TEXT("effects")};
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : SettingsResult.Values)
		{
			const TCHAR* Name = *Pair.Key;
			bool bIsResultField = false;
			for (const TCHAR* ResultField : ResultFields)
			{
				bIsResultField |= FCString::Strcmp(ResultField, Name) == 0;
			}
			if (!bIsResultField)
			{
				return MakeQuotableName(Name);
			}
		}
		return FString();
	}

	// The inference workers at one moment: the Kimodo worker, the workers that run, and whether anything is queued or generating.
	struct FWorkerSnapshot
	{
		FAnimGenOfflineWorkerStatus KimodoWorker;
		TArray<FString> RunningWorkerNames;
		bool bIsGenerating = false;

		bool IsKimodoWorkerRunning() const
		{
			return KimodoWorker.bIsRunning && !KimodoWorker.bIsExiting;
		}
	};

	// Reads the inference workers, which AnimGenOffline owns, in one pass. Fails when the Kimodo generator is not registered.
	bool TakeWorkerSnapshot(FWorkerSnapshot& OutSnapshot, FString& OutError)
	{
		UAnimGenOfflineScriptingSubsystem* Scripting = FindAnimGenOfflineScripting(OutError);
		if (!Scripting)
		{
			return false;
		}
		TArray<FAnimGenOfflineWorkerStatus> Statuses;
		bool bGathered = false;
#if WITH_DEV_AUTOMATION_TESTS
		if (GTestOverrides && GTestOverrides->GatherWorkerStatuses)
		{
			GTestOverrides->GatherWorkerStatuses(Statuses);
			bGathered = true;
		}
#endif
		if (!bGathered && !Scripting->GetWorkerStatuses(Statuses))
		{
			OutError = TEXT("the inference workers could not be read");
			return false;
		}

		const UClass* KimodoClass = UKimodoPoseGenerator::StaticClass();
		bool bFoundKimodoWorker = false;
		OutSnapshot.RunningWorkerNames.Reset(Statuses.Num());
		for (FAnimGenOfflineWorkerStatus& Status : Statuses)
		{
			if (Status.bIsRunning && !Status.bIsExiting)
			{
				OutSnapshot.RunningWorkerNames.Add(Status.GeneratorDisplayName.IsEmpty() ? FPaths::GetCleanFilename(Status.ScriptPath) : Status.GeneratorDisplayName);
			}
			if (!bFoundKimodoWorker && Status.GeneratorClass.Get() == KimodoClass)
			{
				bFoundKimodoWorker = true;
				OutSnapshot.bIsGenerating = Status.bIsGenerating;
				OutSnapshot.KimodoWorker = MoveTemp(Status);
			}
		}
		if (!bFoundKimodoWorker)
		{
			OutError = TEXT("the Kimodo inference worker is unknown to AnimGenOffline, the Kimodo pose generator is not registered");
		}
		return bFoundKimodoWorker;
	}

	// What the text encoder cache folder holds: quantized encoder weights, one folder per configuration, and prompt encoding files.
	struct FTextEncoderCacheUsage
	{
		uint64 EncoderWeightsBytes = 0;
		uint64 PromptEncodingsBytes = 0;
		int32 NumEncoderWeightSets = 0;
		int32 NumPromptEncodingFiles = 0;

		uint64 GetTotalBytes() const
		{
			return EncoderWeightsBytes + PromptEncodingsBytes;
		}
	};

	// The last measurement of the cache folder. A status that is polled reuses it for a few seconds, since measuring walks the disk.
	struct FTextEncoderCacheMemo
	{
		FTextEncoderCacheUsage Usage;
		FString Directory;
		double TimeSeconds = -1.0;
	};
	FTextEncoderCacheMemo GTextEncoderCacheMemo;
	constexpr double TextEncoderCacheMemoSeconds = 5.0;

	// Measures the cache folder on disk. A folder that does not exist measures as empty. A recent measurement of the same folder is
	// reused when the caller allows it, so only callers that need the exact size of this moment pay for the walk.
	FTextEncoderCacheUsage MeasureTextEncoderCache(bool bAllowRecentMeasurement)
	{
#if WITH_DEV_AUTOMATION_TESTS
		// A test changes the folder between two reads, so it always gets a measurement of this moment.
		bAllowRecentMeasurement = bAllowRecentMeasurement && GTestOverrides == nullptr;
#endif
		const FString CacheDirectory = UKimodoSettings::GetTextEncoderCacheDir();
		const double NowSeconds = FPlatformTime::Seconds();
		if (bAllowRecentMeasurement && GTextEncoderCacheMemo.TimeSeconds >= 0.0 && NowSeconds - GTextEncoderCacheMemo.TimeSeconds < TextEncoderCacheMemoSeconds
			&& GTextEncoderCacheMemo.Directory.Equals(CacheDirectory, ESearchCase::CaseSensitive))
		{
			return GTextEncoderCacheMemo.Usage;
		}

		FTextEncoderCacheUsage Usage;
		IFileManager& FileManager = IFileManager::Get();
		if (FileManager.DirectoryExists(*CacheDirectory))
		{
			// Each folder holds the weights of one encoder configuration. Files next to the folders are prompt encodings.
			TArray<FString> WeightDirectories;
			FileManager.IterateDirectoryStat(*CacheDirectory,
				[&Usage, &WeightDirectories](const TCHAR* Path, const FFileStatData& StatData)
				{
					if (StatData.bIsDirectory)
					{
						WeightDirectories.Emplace(Path);
					}
					else if (StatData.FileSize > 0)
					{
						Usage.PromptEncodingsBytes += static_cast<uint64>(StatData.FileSize);
						++Usage.NumPromptEncodingFiles;
					}
					return true;
				});
			Usage.NumEncoderWeightSets = WeightDirectories.Num();
			for (const FString& WeightDirectory : WeightDirectories)
			{
				FileManager.IterateDirectoryStatRecursively(*WeightDirectory,
					[&Usage](const TCHAR* Path, const FFileStatData& StatData)
					{
						if (!StatData.bIsDirectory && StatData.FileSize > 0)
						{
							Usage.EncoderWeightsBytes += static_cast<uint64>(StatData.FileSize);
						}
						return true;
					});
			}
		}
		GTextEncoderCacheMemo.Usage = Usage;
		GTextEncoderCacheMemo.Directory = CacheDirectory;
		GTextEncoderCacheMemo.TimeSeconds = NowSeconds;
		return Usage;
	}

	// The first link or junction inside the cache folder, or an empty text. Deleting the folder would follow it and empty its target.
	FString FindLinkInTextEncoderCache()
	{
		IFileManager& FileManager = IFileManager::Get();
		FString LinkPath;
		TArray<FString> PendingDirectories;
		PendingDirectories.Add(UKimodoSettings::GetTextEncoderCacheDir());
		FString Directory;
		while (LinkPath.IsEmpty() && !PendingDirectories.IsEmpty())
		{
			Directory = PendingDirectories.Pop(EAllowShrinking::No);
			FileManager.IterateDirectoryStat(*Directory,
				[&FileManager, &LinkPath, &PendingDirectories](const TCHAR* Path, const FFileStatData& StatData)
				{
					if (FileManager.IsSymlink(Path))
					{
						LinkPath = Path;
						return false;
					}
					if (StatData.bIsDirectory)
					{
						PendingDirectories.Emplace(Path);
					}
					return true;
				});
		}
		return LinkPath;
	}

	TSharedRef<FJsonObject> MakeTextEncoderCacheJson(const FTextEncoderCacheUsage& Usage)
	{
		const TSharedRef<FJsonObject> Cache = MakeShared<FJsonObject>();
		Cache->SetStringField(TEXT("directory"), FPaths::ConvertRelativePathToFull(UKimodoSettings::GetTextEncoderCacheDir()));
		Cache->SetNumberField(TEXT("total_bytes"), static_cast<double>(Usage.GetTotalBytes()));
		Cache->SetNumberField(TEXT("encoder_weights_bytes"), static_cast<double>(Usage.EncoderWeightsBytes));
		Cache->SetNumberField(TEXT("num_encoder_weight_sets"), Usage.NumEncoderWeightSets);
		Cache->SetNumberField(TEXT("prompt_encodings_bytes"), static_cast<double>(Usage.PromptEncodingsBytes));
		Cache->SetNumberField(TEXT("num_prompt_encoding_files"), Usage.NumPromptEncodingFiles);
		return Cache;
	}

	// The model status of a worker snapshot, plus what the text encoder cache holds on disk.
	TSharedRef<FJsonObject> MakeSnapshotStatusJson(const FWorkerSnapshot& Snapshot, const UKimodoSettings& Settings, bool bAllowRecentCacheMeasurement)
	{
		const FTextEncoderCacheUsage CacheUsage = MeasureTextEncoderCache(bAllowRecentCacheMeasurement);
		const TSharedRef<FJsonObject> Result = MakeModelStatusJson(Snapshot.KimodoWorker, Settings);
		Result->SetNumberField(TEXT("text_encoder_cache_bytes"), static_cast<double>(CacheUsage.GetTotalBytes()));
		Result->SetObjectField(TEXT("text_encoder_cache"), MakeTextEncoderCacheJson(CacheUsage));
		return Result;
	}

	// Sends the Kimodo worker a request that generates nothing, or hands it to the override of a running test.
	bool RunControlRequest(const FAnimGenOfflineInferenceInput& Input, double TimeoutSeconds, bool bLaunchWorker, FAnimGenOfflineWorkerControlResult& OutResult,
		FString& OutError)
	{
#if WITH_DEV_AUTOMATION_TESTS
		if (GTestOverrides && GTestOverrides->RunWorkerControlRequest)
		{
			return GTestOverrides->RunWorkerControlRequest(Input, TimeoutSeconds, bLaunchWorker, OutResult, OutError);
		}
#endif
		UAnimGenOfflineScriptingSubsystem* Scripting = FindAnimGenOfflineScripting(OutError);
		return Scripting && Scripting->RunWorkerControlRequest(UKimodoPoseGenerator::StaticClass(), Input, TimeoutSeconds, bLaunchWorker, OutResult, OutError);
	}

	// A request for the Kimodo worker that generates nothing: the request kind its script reads and every setting a request carries.
	FAnimGenOfflineInferenceInput MakeControlRequestInput(const UKimodoSettings& Settings, const TCHAR* RequestKind)
	{
		FAnimGenOfflineInferenceInput Input;
		Input.NumFramesToGenerate = 1;
		Input.ModelFrameRate = 30;
		Input.MovementSource = EAnimGenOfflineMovementSource::GeneratedAnimation;
		Input.StringParams.Add(TEXT("request_kind"), RequestKind);
		UKimodoPoseGeneratorEditor::AddWorkerSettingsParams(Settings, Input);
		return Input;
	}

	// Whether the values turn the idle unload off and set its minutes in one call. The minutes need the unload on to be set,
	// so such a call is applied in two steps: everything with the unload on, then the unload off.
	bool TurnsIdleUnloadOffWithMinutes(const FJsonObject& Values)
	{
		bool bTurnsOff = false;
		bool bSetsMinutes = false;
		const FString UnloadName = GET_MEMBER_NAME_CHECKED(UKimodoSettings, bUnloadModelWhenIdle).ToString();
		const FString MinutesName = GET_MEMBER_NAME_CHECKED(UKimodoSettings, IdleUnloadMinutes).ToString();
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : Values.Values)
		{
			bool bValue = true;
			if (FCString::Stricmp(*UnloadName, *Pair.Key) == 0 && Pair.Value.IsValid() && Pair.Value->Type == EJson::Boolean && Pair.Value->TryGetBool(bValue))
			{
				bTurnsOff = !bValue;
			}
			bSetsMinutes |= FCString::Stricmp(*MinutesName, *Pair.Key) == 0;
		}
		return bTurnsOff && bSetsMinutes;
	}

	// Imports the values onto the settings like ImportPropertiesFromJson, in two steps when TurnsIdleUnloadOffWithMinutes says so.
	bool ImportSettingsValues(UKimodoSettings& Settings, const FJsonObject& Values, TArray<UE::AnimGenOffline::Scripting::FClampedPropertyValue>* OutClampedValues,
		FString& OutError)
	{
		using namespace UE::AnimGenOffline::Scripting;

		if (!TurnsIdleUnloadOffWithMinutes(Values))
		{
			return ImportPropertiesFromJson(&Settings, Values, FText::GetEmpty(), OutError, CPF_Config, nullptr, OutClampedValues);
		}
		const FString UnloadName = GET_MEMBER_NAME_CHECKED(UKimodoSettings, bUnloadModelWhenIdle).ToString();
		FJsonObject FirstValues;
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : Values.Values)
		{
			const bool bIsUnload = FCString::Stricmp(*UnloadName, *Pair.Key) == 0;
			FirstValues.SetField(Pair.Key, bIsUnload ? TSharedPtr<FJsonValue>(MakeShared<FJsonValueBoolean>(true)) : Pair.Value);
		}
		FJsonObject SecondValues;
		SecondValues.SetBoolField(UnloadName, false);
		return ImportPropertiesFromJson(&Settings, FirstValues, FText::GetEmpty(), OutError, CPF_Config, nullptr, OutClampedValues)
			&& ImportPropertiesFromJson(&Settings, SecondValues, FText::GetEmpty(), OutError, CPF_Config);
	}

	// The config settings whose values differ between two settings objects, in declaration order. The secret is never compared.
	void FindChangedSettings(const UKimodoSettings& Before, const UKimodoSettings& After, TArray<FName>& OutChangedProperties)
	{
		OutChangedProperties.Reset();
		for (TFieldIterator<FProperty> PropertyIt(Before.GetClass()); PropertyIt; ++PropertyIt)
		{
			const FProperty* Property = *PropertyIt;
			if (Property && Property->HasAnyPropertyFlags(CPF_Config) && !IsSecretSetting(*Property)
				&& !Property->Identical_InContainer(&Before, &After))
			{
				OutChangedProperties.Add(Property->GetFName());
			}
		}
	}

	// What stopping the workers did, as fields of a result. The shutdown cancels every queued and running generation,
	// so one was canceled exactly when one was queued or running before it.
	void AddShutdownFields(FJsonObject& Result, const FWorkerSnapshot& Before, bool bWorkersWereStopped)
	{
		using namespace UE::AnimGenOffline::Scripting;

		const TArray<FString> NoWorkerNames;
		Result.SetBoolField(TEXT("worker_was_running"), Before.IsKimodoWorkerRunning());
		Result.SetArrayField(TEXT("workers_stopped"), MakeJsonStringArray(bWorkersWereStopped ? Before.RunningWorkerNames : NoWorkerNames));
		Result.SetBoolField(TEXT("generation_canceled"), bWorkersWereStopped && Before.bIsGenerating);
	}
}

void UKimodoScriptingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ToolsetRegistration = MakeUnique<UE::Toolset::FToolsetRegistration>(StaticClass());
}

void UKimodoScriptingSubsystem::Deinitialize()
{
	ToolsetRegistration.Reset();
	Super::Deinitialize();
}

UObject* UKimodoScriptingSubsystem::ResolveToolDispatchTarget() const
{
	return GEditor ? GEditor->GetEditorSubsystem<UKimodoScriptingSubsystem>() : nullptr;
}

FString UKimodoScriptingSubsystem::GetSettings()
{
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::Kimodo::Scripting;
	return JsonToString(MakeSettingsJson(GetSettingsObject()));
}

FString UKimodoScriptingSubsystem::SetSettings(const FString& SettingsJson)
{
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::Kimodo::Scripting;
	const TCHAR* FunctionName = TEXT("SetSettings");

	FString Error;
	const TSharedPtr<FJsonObject> ParsedSettings = ParseJsonObject(SettingsJson, Error);
	if (!ParsedSettings.IsValid())
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("SettingsJson is invalid, %s"), *Error));
		return FString();
	}

	// The shape GetSettings returns carries the values in its settings object. A value next to that object would be ignored, so it is refused.
	const FJsonObject* Values = ParsedSettings.Get();
	const TSharedPtr<FJsonObject>* GroupedValues = nullptr;
	if (ParsedSettings->TryGetObjectField(SettingsField, GroupedValues) && GroupedValues && GroupedValues->IsValid())
	{
		const FString StrayName = FindValueNextToSettings(*ParsedSettings);
		if (!StrayName.IsEmpty())
		{
			RaiseScriptError(FunctionName, FString::Printf(
				TEXT("%s stands next to the settings object and would be ignored. Put every value inside settings, or pass a flat object of names and values. Nothing was changed"),
				*StrayName));
			return FString();
		}
		Values = GroupedValues->Get();
	}
	UKimodoSettings* Settings = GetSettingsObject();
	if (!Settings || !Values || Values->Values.IsEmpty())
	{
		RaiseScriptError(FunctionName, TEXT("SettingsJson names no setting. Pass an object such as {\"TextEncoderPlacement\": \"Gpu\"}, GetSettings lists the names"));
		return FString();
	}

	// Scripts never handle the token, so a value for it is refused before anything is read from it.
	const FString SecretName = FindSecretSettingName(*Settings, *Values);
	if (!SecretName.IsEmpty())
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("%s cannot be set by script. Ask the user to enter it in Editor Preferences, Plugins, Kimodo. Nothing was changed"), *SecretName));
		return FString();
	}

	// Unknown names are refused here, so the error lists the settings a script can set and leaves the token out.
	TArray<FString> ValidNames;
	const FString UnknownName = FindUnknownSettingName(*Settings, *Values, ValidNames);
	if (!UnknownName.IsEmpty())
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("there is no Kimodo setting named %s. Valid names: %s"), *UnknownName, *FString::Join(ValidNames, TEXT(", "))));
		return FString();
	}

	// The whole outcome is decided on a copy first: values, clamps and edit conditions, in the order the import applies them.
	// Only a call that would succeed as a whole touches the settings, the config file or the workers.
	const TStrongObjectPtr<UKimodoSettings> TrialSettings(MakeSettingsCopy(*Settings));
	TArray<FName> ChangedProperties;
	TArray<FClampedPropertyValue> ClampedValues;
	if (!TrialSettings.IsValid())
	{
		RaiseScriptError(FunctionName, TEXT("the settings could not be copied to check the change. Nothing was changed"));
		return FString();
	}
	if (!ImportSettingsValues(*TrialSettings.Get(), *Values, &ClampedValues, Error))
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("%s. Nothing was changed"), *Error));
		return FString();
	}
	FindChangedSettings(*Settings, *TrialSettings.Get(), ChangedProperties);
	if (!ChangedProperties.IsEmpty() && !IsSettingsWritable(*Settings, Error))
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("%s. Nothing was changed"), *Error));
		return FString();
	}

	const bool bReloadRequired = ChangedProperties.Contains(GET_MEMBER_NAME_CHECKED(UKimodoSettings, ModelPlacement))
		|| ChangedProperties.Contains(GET_MEMBER_NAME_CHECKED(UKimodoSettings, TextEncoderPlacement))
		|| ChangedProperties.Contains(GET_MEMBER_NAME_CHECKED(UKimodoSettings, TextEncoderPrecision));
	const bool bIdleUnloadChanged = ChangedProperties.Contains(GET_MEMBER_NAME_CHECKED(UKimodoSettings, bUnloadModelWhenIdle))
		|| ChangedProperties.Contains(GET_MEMBER_NAME_CHECKED(UKimodoSettings, IdleUnloadMinutes));

	FWorkerSnapshot WorkersBefore;
	FString WorkerError;
	UAnimGenOfflineScriptingSubsystem* Scripting = FindAnimGenOfflineScripting(WorkerError);
	const bool bWorkersKnown = TakeWorkerSnapshot(WorkersBefore, WorkerError);

	// A loaded model no longer fits a changed placement or precision. The queue is canceled with the workers, so no queued
	// generation starts a worker again behind the caller's back.
	const bool bWorkersWereStopped = bReloadRequired && Scripting != nullptr;
	if (bWorkersWereStopped && Scripting)
	{
		ShutdownWorkersAndGenerations();
	}

	// The settings object saves itself from its own PostEditChangeProperty when it is the user settings. It stops the
	// workers there too, unless this function has done so already.
	if (!ChangedProperties.IsEmpty())
	{
		const TGuardValue<bool> ScriptedChange(bIsApplyingScriptedSettings, bWorkersWereStopped);
		if (!ImportSettingsValues(*Settings, *Values, nullptr, Error) || !SaveSettings(*Settings, Error))
		{
			RaiseScriptError(FunctionName, FString::Printf(TEXT("the change passed its check but could not be applied or saved, %s%s"), *Error,
				bWorkersWereStopped ? TEXT(". The inference workers were stopped for the change before, which canceled every queued and running generation") : TEXT("")));
			return FString();
		}
	}

	FWorkerSnapshot WorkersAfter;
	bool bWorkersKnownAfter = TakeWorkerSnapshot(WorkersAfter, WorkerError);
	const bool bWorkerShutDown = bWorkersWereStopped && bWorkersKnown && WorkersBefore.IsKimodoWorkerRunning();
	const bool bGenerationCanceled = bWorkersWereStopped && bWorkersKnown && WorkersBefore.bIsGenerating;

	// A worker that runs idle gets a changed idle timeout right away. One that generates gets it with its next request.
	bool bIdleSettingsSent = false;
	bool bIdleSettingsPending = false;
	FString IdleSendError;
	const bool bCanSendIdleSettings = bIdleUnloadChanged && bWorkersKnownAfter && WorkersAfter.IsKimodoWorkerRunning() && !WorkersAfter.bIsGenerating;
	if (bCanSendIdleSettings)
	{
		constexpr double IdleSettingsWaitSeconds = 10.0;
		FAnimGenOfflineWorkerControlResult SendResult;
		const bool bSent = RunControlRequest(MakeControlRequestInput(*Settings, TEXT("apply_settings")), IdleSettingsWaitSeconds, false, SendResult, IdleSendError);
		bIdleSettingsSent = bSent && SendResult.bSent && SendResult.bFinished && SendResult.bSucceeded;
		bIdleSettingsPending = bSent && SendResult.bSent && !SendResult.bFinished;
		if (bSent && !bIdleSettingsSent && IdleSendError.IsEmpty())
		{
			IdleSendError = !SendResult.bSent ? FString(TEXT("the worker stopped before the request reached it")) : SendResult.ErrorMessage;
		}
		bWorkersKnownAfter = TakeWorkerSnapshot(WorkersAfter, WorkerError);
	}

	TArray<FString> Effects;
	Effects.Reserve(5);
	if (ChangedProperties.IsEmpty())
	{
		Effects.Add(TEXT("No value differed from the current settings, so nothing was saved and the worker was left alone."));
	}
	else
	{
		Effects.Add(TEXT("The settings were saved to the per user editor config."));
	}
	if (bWorkerShutDown)
	{
		Effects.Add(TEXT("Every inference worker was stopped because a model placement or precision changed, which freed the loaded Kimodo model. ")
			TEXT("The next generation starts the worker again and loads the model with the new configuration, so it takes longer than a warm generation."));
	}
	else if (bWorkersWereStopped && bWorkersKnown && !WorkersBefore.RunningWorkerNames.IsEmpty())
	{
		Effects.Add(TEXT("No Kimodo worker was running, so no model had to be unloaded. The workers of other pose generators listed in workers_stopped were stopped. ")
			TEXT("The next generation starts the Kimodo worker and loads the model with the new configuration."));
	}
	else if (bReloadRequired && bWorkersKnown)
	{
		Effects.Add(TEXT("No inference worker was running, so no model had to be unloaded and no worker was stopped. ")
			TEXT("The next generation starts the Kimodo worker and loads the model with the new configuration."));
	}
	else if (bWorkersWereStopped)
	{
		Effects.Add(TEXT("Every inference worker was stopped, but which ones were running could not be read. ")
			TEXT("The next generation loads the model with the new configuration."));
	}
	else if (bReloadRequired)
	{
		Effects.Add(TEXT("The next generation loads the model with the new configuration."));
	}
	if (bGenerationCanceled)
	{
		Effects.Add(TEXT("Every queued and running generation was canceled, start them again."));
	}
	if (bReloadRequired)
	{
		Effects.Add(TEXT("Existing animations stay as they are and their sections stay up to date, because settings are no input of a section. ")
			TEXT("Generate a section with force to make it use the new configuration."));
	}
	if (bIdleSettingsSent)
	{
		Effects.Add(TEXT("The idle unload settings were sent to the running Kimodo worker, which uses them from now on. Its idle time counts from now."));
	}
	else if (bIdleSettingsPending)
	{
		Effects.Add(TEXT("The idle unload settings were sent to the running Kimodo worker, which had not taken them within 10 seconds. It applies them once it reads the request, and generations wait for that."));
	}
	else if (bCanSendIdleSettings)
	{
		Effects.Add(FString::Printf(TEXT("The idle unload settings could not be sent to the running Kimodo worker (%s). It keeps its previous timeout until its next generation request."),
			*IdleSendError));
	}
	else if (bIdleUnloadChanged && bWorkersKnownAfter && WorkersAfter.IsKimodoWorkerRunning())
	{
		Effects.Add(TEXT("A generation is queued or running, so the idle unload settings reach the Kimodo worker with its next generation request."));
	}
	else if (bIdleUnloadChanged)
	{
		Effects.Add(TEXT("No Kimodo worker runs, so the idle unload settings take effect when the next generation starts it."));
	}

	const TSharedRef<FJsonObject> Result = MakeSettingsJson(Settings);
	Result->SetArrayField(TEXT("changed"), MakeJsonNameArray(ChangedProperties));
	Result->SetArrayField(TEXT("clamped"), MakeClampedValuesJson(ClampedValues));
	Result->SetBoolField(TEXT("idle_settings_sent_to_worker"), bIdleSettingsSent);
	Result->SetBoolField(TEXT("idle_settings_pending"), bIdleSettingsPending);
	if (bWorkersKnown)
	{
		AddShutdownFields(*Result, WorkersBefore, bWorkersWereStopped);
	}
	else
	{
		Result->SetField(TEXT("worker_was_running"), MakeShared<FJsonValueNull>());
		Result->SetArrayField(TEXT("workers_stopped"), TArray<TSharedPtr<FJsonValue>>());
		Result->SetBoolField(TEXT("generation_canceled"), false);
	}
	Result->SetBoolField(TEXT("worker_shut_down"), bWorkerShutDown);
	Result->SetBoolField(TEXT("worker_exit_pending"), bWorkersKnownAfter && WorkersAfter.KimodoWorker.bIsExiting);
	Result->SetArrayField(TEXT("effects"), MakeJsonStringArray(Effects));
	return JsonToString(Result);
}

FString UKimodoScriptingSubsystem::GetModelStatus()
{
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::Kimodo::Scripting;

	FString Error;
	FWorkerSnapshot Workers;
	const UKimodoSettings* Settings = GetSettingsObject();
	if (!Settings || !TakeWorkerSnapshot(Workers, Error))
	{
		RaiseScriptError(TEXT("GetModelStatus"), Error);
		return FString();
	}

	// This function is polled while a generation runs, so it may reuse a cache measurement that is a few seconds old.
	return JsonToString(MakeSnapshotStatusJson(Workers, *Settings, true));
}

FString UKimodoScriptingSubsystem::LoadModel(float TimeoutSeconds)
{
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::Kimodo::Scripting;
	const TCHAR* FunctionName = TEXT("LoadModel");

	constexpr float MinTimeoutSeconds = 1.0f;
	constexpr float MaxTimeoutSeconds = 3600.0f;
	if (!FMath::IsFinite(TimeoutSeconds) || TimeoutSeconds < MinTimeoutSeconds || TimeoutSeconds > MaxTimeoutSeconds)
	{
		RaiseScriptError(FunctionName, TEXT("TimeoutSeconds must be a number from 1 to 3600. Nothing was started"));
		return FString();
	}
	FString Error;
	FWorkerSnapshot WorkersBefore;
	const UKimodoSettings* Settings = GetSettingsObject();
	if (!Settings || !TakeWorkerSnapshot(WorkersBefore, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	if (WorkersBefore.bIsGenerating)
	{
		RaiseScriptError(FunctionName, TEXT("a generation is queued or running, which loads the model itself. Wait until it ends, then call GetModelStatus. Nothing was started"));
		return FString();
	}

	// The worker loads with the settings of now, checks access first and generates nothing. A loaded model on these settings is kept.
	FAnimGenOfflineWorkerControlResult Result;
	if (!RunControlRequest(MakeControlRequestInput(*Settings, TEXT("load_model")), TimeoutSeconds, true, Result, Error))
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the model load could not be started, %s"), *Error));
		return FString();
	}
	if (Result.bFinished && !Result.bSucceeded)
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the Kimodo worker could not load the model: %s"),
			*Result.ErrorMessage.Replace(TEXT("**"), TEXT("")).Replace(TEXT("\n"), TEXT(" ")).TrimStartAndEnd()));
		return FString();
	}

	FWorkerSnapshot WorkersAfter;
	if (!TakeWorkerSnapshot(WorkersAfter, Error))
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the model load was sent, but %s"), *Error));
		return FString();
	}
	const TSharedRef<FJsonObject> Status = MakeSnapshotStatusJson(WorkersAfter, *Settings, true);
	Status->SetBoolField(TEXT("load_finished"), Result.bFinished);
	Status->SetNumberField(TEXT("load_seconds"), Result.Seconds);
	Status->SetBoolField(TEXT("worker_was_running"), WorkersBefore.IsKimodoWorkerRunning());
	if (!Result.bFinished)
	{
		Status->SetStringField(TEXT("load_note"), FString::Printf(
			TEXT("The load did not finish within %.0f seconds and goes on in the worker. Generations wait until it ends. Call GetModelStatus until model_state is loaded."),
			TimeoutSeconds));
	}
	return JsonToString(Status);
}

FString UKimodoScriptingSubsystem::UnloadModel()
{
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::Kimodo::Scripting;
	const TCHAR* FunctionName = TEXT("UnloadModel");

	FString Error;
	FWorkerSnapshot WorkersBefore;
	const UKimodoSettings* Settings = GetSettingsObject();
	UAnimGenOfflineScriptingSubsystem* Scripting = FindAnimGenOfflineScripting(Error);
	if (!Settings || !Scripting || !TakeWorkerSnapshot(WorkersBefore, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}

	// The model lives in the worker process, so stopping the workers is what unloads it, as the Kimodo menu entry does.
	ShutdownWorkersAndGenerations();

	FWorkerSnapshot WorkersAfter;
	if (!TakeWorkerSnapshot(WorkersAfter, Error))
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the inference workers were shut down, but %s"), *Error));
		return FString();
	}
	// Everything was canceled, but the generation that ran only leaves the manager on its next tick.
	WorkersAfter.KimodoWorker.bIsGenerating = false;
	const TSharedRef<FJsonObject> Status = MakeSnapshotStatusJson(WorkersAfter, *Settings, true);
	AddShutdownFields(*Status, WorkersBefore, true);
	return JsonToString(Status);
}

FString UKimodoScriptingSubsystem::ClearTextEncoderCache()
{
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::Kimodo::Scripting;
	const TCHAR* FunctionName = TEXT("ClearTextEncoderCache");

	FString Error;
	FWorkerSnapshot WorkersBefore;
	const UKimodoSettings* Settings = GetSettingsObject();
	UAnimGenOfflineScriptingSubsystem* Scripting = FindAnimGenOfflineScripting(Error);
	if (!Settings || !Scripting || !TakeWorkerSnapshot(WorkersBefore, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}

	const FString CacheDirectory = FPaths::ConvertRelativePathToFull(UKimodoSettings::GetTextEncoderCacheDir());
	const FTextEncoderCacheUsage UsageBefore = MeasureTextEncoderCache(false);

	// Nothing to delete means nothing to stop: a loaded model and a running generation are left alone.
	if (!IFileManager::Get().DirectoryExists(*CacheDirectory) || UsageBefore.GetTotalBytes() == 0)
	{
		const TSharedRef<FJsonObject> Status = MakeSnapshotStatusJson(WorkersBefore, *Settings, false);
		Status->SetNumberField(TEXT("freed_bytes"), 0);
		Status->SetObjectField(TEXT("deleted"), MakeTextEncoderCacheJson(UsageBefore));
		Status->SetStringField(TEXT("cache_directory"), CacheDirectory);
		AddShutdownFields(*Status, WorkersBefore, false);
		return JsonToString(Status);
	}

	// The delete is recursive and would follow a link out of the folder, so a folder that holds one is refused before anything stops.
	const FString LinkPath = FindLinkInTextEncoderCache();
	if (!LinkPath.IsEmpty())
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("the cache folder holds a link or junction, %s, and deleting the folder would empty what it points at. Remove the link by hand. Nothing was stopped or deleted"),
			*LinkPath));
		return FString();
	}

	// The workers stop first, since a worker may hold the cached files open, and the queue is canceled with them, so no
	// queued generation starts a worker that rebuilds the cache right after it was deleted.
	ShutdownWorkersAndGenerations();

	// A worker that is still exiting can hold files, which would leave the folder half deleted. Give it a moment to end.
	const double WorkerExitWaitSeconds = GetWorkerExitWaitSeconds();
	constexpr float WorkerExitPollSeconds = 0.25f;
	FWorkerSnapshot WorkersAfter;
	const double WaitEndSeconds = FPlatformTime::Seconds() + WorkerExitWaitSeconds;
	bool bWorkersKnownAfter = TakeWorkerSnapshot(WorkersAfter, Error);
	while (bWorkersKnownAfter && WorkersAfter.KimodoWorker.bIsRunning && FPlatformTime::Seconds() < WaitEndSeconds)
	{
		FPlatformProcess::Sleep(WorkerExitPollSeconds);
		bWorkersKnownAfter = TakeWorkerSnapshot(WorkersAfter, Error);
	}
	if (!bWorkersKnownAfter)
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the inference workers were shut down, but %s. Nothing was deleted"), *Error));
		return FString();
	}
	if (WorkersAfter.KimodoWorker.bIsRunning)
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("the Kimodo worker was shut down but its process has not ended after %d seconds and may hold cached files. Nothing was deleted, call ClearTextEncoderCache again in a few seconds"),
			static_cast<int32>(WorkerExitWaitSeconds)));
		return FString();
	}

	const bool bDeleted = UKimodoSettings::DeleteTextEncoderCache();
	const FTextEncoderCacheUsage UsageAfter = MeasureTextEncoderCache(false);
	if (!bDeleted || UsageAfter.GetTotalBytes() > 0)
	{
		const uint64 NumFreedBytes = UsageBefore.GetTotalBytes() > UsageAfter.GetTotalBytes() ? UsageBefore.GetTotalBytes() - UsageAfter.GetTotalBytes() : 0;
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("the cache folder %s could only be deleted in part: %llu bytes were freed and %llu bytes remain. A file is in use, call ClearTextEncoderCache again in a few seconds"),
			*CacheDirectory, NumFreedBytes, UsageAfter.GetTotalBytes()));
		return FString();
	}

	// Everything was canceled, but the generation that ran only leaves the manager on its next tick.
	WorkersAfter.KimodoWorker.bIsGenerating = false;
	const TSharedRef<FJsonObject> Status = MakeSnapshotStatusJson(WorkersAfter, *Settings, false);
	Status->SetNumberField(TEXT("freed_bytes"), static_cast<double>(UsageBefore.GetTotalBytes()));
	Status->SetObjectField(TEXT("deleted"), MakeTextEncoderCacheJson(UsageBefore));
	Status->SetStringField(TEXT("cache_directory"), CacheDirectory);
	AddShutdownFields(*Status, WorkersBefore, true);
	return JsonToString(Status);
}

#undef LOCTEXT_NAMESPACE
