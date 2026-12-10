// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineScriptingSubsystem.h"

#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineGenerationManager.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflinePoseGeneratorEditor.h"
#include "AnimGenOfflineRegistry.h"
#include "AnimGenOfflineWorkerProcess.h"
#include "Containers/StringView.h"
#include "DynamicRHI.h"
#include "Editor.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "RHIStats.h"
#include "SAnimGenOfflineAddCharacterDialog.h"
#include "Scripting/AnimGenOfflineScriptingUtils.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace UE::AnimGenOffline::Scripting::SettingsHelpers
{
	const TCHAR* const EditorSettingsGroup = TEXT("editor_settings");
	const TCHAR* const UserStateGroup = TEXT("user_state");
	const TCHAR* const GlobalSettingsGroup = TEXT("global_settings");
	const TCHAR* const InfoField = TEXT("info");
	const TCHAR* const ClampedField = TEXT("clamped");
	const TCHAR* const LiveUpdateField = TEXT("live_update_enabled");

	// A setting name is cut to this length before it is looked up or quoted in an error.
	constexpr int32 MaxSettingNameLength = 256;

	// The user state property that live_update_enabled stands for.
	FName GetLiveUpdatePropertyName()
	{
		static const FName PropertyName("bLiveUpdateEnabled");
		return PropertyName;
	}

	FAnimGenOfflineRegistry* GetRegistry()
	{
		FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
		return Module ? &Module->GetRegistry() : nullptr;
	}

	// The property behind each registered global setting, so a setting that has an id is listed under that id only.
	void GatherGlobalSettingProperties(TSet<const FProperty*>& OutProperties)
	{
		const FAnimGenOfflineRegistry* Registry = GetRegistry();
		if (!Registry)
		{
			return;
		}
		TArray<FName> SettingIds;
		Registry->GetGlobalSettingIds(SettingIds);
		OutProperties.Reserve(SettingIds.Num());
		for (const FName& SettingId : SettingIds)
		{
			UObject* SettingsObject = nullptr;
			if (const FProperty* Property = Registry->ResolveGlobalSettingProperty(SettingId, SettingsObject))
			{
				OutProperties.Add(Property);
			}
		}
	}

	// Adds the config properties of a settings object as one group of values, and describes each under its name.
	// Properties in SkippedProperties are listed elsewhere, so every setting appears once.
	void AddSettingsGroup(const UObject* SettingsObject, const TCHAR* GroupName, const TSet<const FProperty*>& SkippedProperties,
		FJsonObject& Result, FJsonObject& Info)
	{
		const TSharedRef<FJsonObject> Values = MakeShared<FJsonObject>();
		if (SettingsObject)
		{
			for (TFieldIterator<FProperty> PropertyIt(SettingsObject->GetClass()); PropertyIt; ++PropertyIt)
			{
				if (!IsScriptableProperty(*PropertyIt, SettingsObject, CPF_Config) || SkippedProperties.Contains(*PropertyIt))
				{
					continue;
				}
				Values->SetField(PropertyIt->GetName(), ExportPropertyToJson(*PropertyIt, SettingsObject));
				const TSharedRef<FJsonObject> Description = DescribePropertyToJson(*PropertyIt, SettingsObject);
				Description->SetStringField(TEXT("group"), GroupName);
				Info.SetObjectField(PropertyIt->GetName(), Description);
			}
		}
		Result.SetObjectField(GroupName, Values);
	}

	TSharedRef<FJsonObject> MakeSettingsJson()
	{
		const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		const TSharedRef<FJsonObject> Info = MakeShared<FJsonObject>();
		const UAnimGenOfflineEditorUserState* UserState = GetDefault<UAnimGenOfflineEditorUserState>();

		// Live Updates is listed as live_update_enabled and the draw toggles under their global setting ids, not also in user_state.
		TSet<const FProperty*> ListedElsewhere;
		GatherGlobalSettingProperties(ListedElsewhere);
		const FProperty* LiveUpdateProperty = UserState ? UserState->GetClass()->FindPropertyByName(GetLiveUpdatePropertyName()) : nullptr;
		Result->SetBoolField(LiveUpdateField, UserState && UserState->IsLiveUpdateEnabled());
		if (LiveUpdateProperty && UserState)
		{
			ListedElsewhere.Add(LiveUpdateProperty);
			const TSharedRef<FJsonObject> Description = DescribePropertyToJson(LiveUpdateProperty, UserState);
			Description->SetStringField(TEXT("group"), TEXT(""));
			Description->SetStringField(TEXT("property"), LiveUpdateProperty->GetName());
			Info->SetObjectField(LiveUpdateField, Description);
		}
		AddSettingsGroup(GetDefault<UAnimGenOfflineEditorSettings>(), EditorSettingsGroup, ListedElsewhere, *Result, *Info);
		AddSettingsGroup(UserState, UserStateGroup, ListedElsewhere, *Result, *Info);

		const TSharedRef<FJsonObject> GlobalValues = MakeShared<FJsonObject>();
		if (const FAnimGenOfflineRegistry* Registry = GetRegistry())
		{
			TArray<FName> SettingIds;
			Registry->GetGlobalSettingIds(SettingIds);
			for (const FName& SettingId : SettingIds)
			{
				UObject* SettingsObject = nullptr;
				const FProperty* Property = Registry->ResolveGlobalSettingProperty(SettingId, SettingsObject);
				if (!Property || !SettingsObject)
				{
					continue;
				}
				const FString SettingName = SettingId.ToString();
				GlobalValues->SetField(SettingName, ExportPropertyToJson(Property, SettingsObject));
				const TSharedRef<FJsonObject> Description = DescribePropertyToJson(Property, SettingsObject);
				Description->SetStringField(TEXT("group"), GlobalSettingsGroup);
				Description->SetStringField(TEXT("settings_object"), GetObjectPathString(SettingsObject->GetClass()));
				Description->SetStringField(TEXT("property"), Property->GetName());
				Info->SetObjectField(SettingName, Description);
			}
		}
		Result->SetObjectField(GlobalSettingsGroup, GlobalValues);
		Result->SetObjectField(InfoField, Info);
		return Result;
	}

	// The values to import onto one settings object, keyed by property name, with the name the caller used for each.
	struct FSettingsEdit
	{
		UObject* SettingsObject = nullptr;
		TSharedRef<FJsonObject> Values = MakeShared<FJsonObject>();
		TMap<FString, FString> CallerNames;

		// Global settings are registered by other code, which may register a property that is not a config property.
		EPropertyFlags RequiredFlags = CPF_Config;
	};

	FSettingsEdit& FindOrAddEdit(TArray<FSettingsEdit>& Edits, UObject* SettingsObject, EPropertyFlags RequiredFlags)
	{
		for (FSettingsEdit& Edit : Edits)
		{
			if (Edit.SettingsObject == SettingsObject && Edit.RequiredFlags == RequiredFlags)
			{
				return Edit;
			}
		}
		FSettingsEdit& Edit = Edits.AddDefaulted_GetRef();
		Edit.SettingsObject = SettingsObject;
		Edit.RequiredFlags = RequiredFlags;
		return Edit;
	}

	bool AreJsonValuesEqual(const TSharedPtr<FJsonValue>& First, const TSharedPtr<FJsonValue>& Second)
	{
		return First.IsValid() && Second.IsValid() && FJsonValue::CompareEqual(*First, *Second);
	}

	// Stores one value for a property. Two names of the same setting are fine as long as they carry the same value.
	bool SetEditValue(FSettingsEdit& Edit, const FString& PropertyName, const FString& CallerName, const TSharedPtr<FJsonValue>& Value, FString& OutError)
	{
		if (const FString* PreviousName = Edit.CallerNames.Find(PropertyName))
		{
			if (!AreJsonValuesEqual(Edit.Values->TryGetField(PropertyName), Value))
			{
				OutError = FString::Printf(TEXT("%s and %s are the same setting but were given different values. Pass the setting once"),
					**PreviousName, *CallerName);
				return false;
			}
			return true;
		}
		Edit.CallerNames.Add(PropertyName, CallerName);
		Edit.Values->SetField(PropertyName, Value);
		return true;
	}

	const FProperty* FindConfigProperty(const UObject* SettingsObject, const FString& Name)
	{
		const FProperty* Property = SettingsObject ? SettingsObject->GetClass()->FindPropertyByName(FName(*Name, FNAME_Find)) : nullptr;
		return IsScriptableProperty(Property, SettingsObject, CPF_Config) ? Property : nullptr;
	}

	// Routes one named value to the settings object that holds it. GroupName limits the lookup to that group.
	// Returns false for an unknown name, and for a conflict with OutError set.
	bool AddSettingValue(const FString& Name, const TSharedPtr<FJsonValue>& Value, const TCHAR* GroupName, TArray<FSettingsEdit>& Edits, FString& OutError)
	{
		UAnimGenOfflineEditorSettings* EditorSettings = GetMutableDefault<UAnimGenOfflineEditorSettings>();
		UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
		const bool bAnyGroup = GroupName == nullptr;
		if (bAnyGroup && Name.Equals(LiveUpdateField, ESearchCase::IgnoreCase))
		{
			return SetEditValue(FindOrAddEdit(Edits, UserState, CPF_Config), GetLiveUpdatePropertyName().ToString(), Name, Value, OutError);
		}
		if (bAnyGroup || GroupName == GlobalSettingsGroup)
		{
			UObject* SettingsObject = nullptr;
			const FAnimGenOfflineRegistry* Registry = GetRegistry();
			const FName SettingId(*Name, FNAME_Find);
			const FProperty* Property = Registry && !SettingId.IsNone() ? Registry->ResolveGlobalSettingProperty(SettingId, SettingsObject) : nullptr;
			if (Property && SettingsObject)
			{
				const EPropertyFlags RequiredFlags = Property->HasAllPropertyFlags(CPF_Config) ? CPF_Config : CPF_None;
				return SetEditValue(FindOrAddEdit(Edits, SettingsObject, RequiredFlags), Property->GetName(), Name, Value, OutError);
			}
		}
		if (bAnyGroup || GroupName == EditorSettingsGroup)
		{
			if (const FProperty* Property = FindConfigProperty(EditorSettings, Name))
			{
				return SetEditValue(FindOrAddEdit(Edits, EditorSettings, CPF_Config), Property->GetName(), Name, Value, OutError);
			}
		}
		if (bAnyGroup || GroupName == UserStateGroup)
		{
			if (const FProperty* Property = FindConfigProperty(UserState, Name))
			{
				return SetEditValue(FindOrAddEdit(Edits, UserState, CPF_Config), Property->GetName(), Name, Value, OutError);
			}
		}
		return false;
	}

	// A script sets the values of this user. A class that keeps its project defaults in a default config file under source control
	// saves them into the config of the user as well, which loads over the project defaults.
	bool IsSavedToUserConfig(const UObject& SettingsObject)
	{
		const UClass* Class = SettingsObject.GetClass();
		return Class && Class->HasAllClassFlags(CLASS_Config | CLASS_DefaultConfig);
	}

	bool IsSettingsWritableForUser(const UObject* SettingsObject, FString& OutError)
	{
		if (!SettingsObject || !IsSavedToUserConfig(*SettingsObject))
		{
			return IsSettingsConfigWritable(SettingsObject, OutError);
		}
		const FString ConfigFilename = SettingsObject->GetClass()->GetConfigName();
		if (IFileManager::Get().FileExists(*ConfigFilename) && IFileManager::Get().IsReadOnly(*ConfigFilename))
		{
			OutError = FString::Printf(
				TEXT("the settings of %s are stored for this user in %s, which is read only, so nothing was changed. Make it writable, then set the values again"),
				*SettingsObject->GetClass()->GetName(), *ConfigFilename);
			return false;
		}
		return true;
	}

	bool SaveSettingsForUser(UObject* SettingsObject, TConstArrayView<FName> ChangedProperties, FString& OutError)
	{
		if (!SettingsObject || !IsSavedToUserConfig(*SettingsObject))
		{
			return SaveSettingsConfig(SettingsObject, OutError);
		}
		UObject::FSaveConfigContext Context;
		Context.Filename = SettingsObject->GetClass()->GetConfigName();
		Context.PropertyNames.Append(ChangedProperties);
		SettingsObject->SaveConfig(Context);
		return true;
	}

	// An import error starts with the C++ property name. The caller gets it with the name the call used for the setting.
	FString MakeCallerError(const FSettingsEdit& Edit, const FString& Error)
	{
		for (const TPair<FString, FString>& CallerName : Edit.CallerNames)
		{
			if (CallerName.Key != CallerName.Value && Error.StartsWith(CallerName.Key + TEXT(" ")))
			{
				return CallerName.Value + Error.RightChop(CallerName.Key.Len());
			}
		}
		return Error;
	}

	// One inference worker script with the pose generator that uses it.
	struct FWorkerGenerator
	{
		FString ScriptPath;
		TStrongObjectPtr<UAnimGenOfflinePoseGenerator> Generator;
		UAnimGenOfflinePoseGeneratorEditor* Editor = nullptr;
	};

	// Asks a throwaway instance of every registered pose generator which worker script it runs.
	void GatherWorkerGenerators(FAnimGenOfflineRegistry& Registry, TArray<FWorkerGenerator>& OutGenerators)
	{
		TArray<TSharedPtr<FAnimGenOfflineGeneratorPickerItem>> GeneratorItems;
		GatherPoseGeneratorPickerItems(GeneratorItems);
		OutGenerators.Reserve(GeneratorItems.Num());
		FString ScriptPath;
		TArray<FString> ExtraPythonPaths;
		for (const TSharedPtr<FAnimGenOfflineGeneratorPickerItem>& GeneratorItem : GeneratorItems)
		{
			UClass* GeneratorClass = GeneratorItem.IsValid() ? GeneratorItem->GeneratorClass.Get() : nullptr;
			if (!GeneratorClass)
			{
				continue;
			}
			UAnimGenOfflinePoseGenerator* Generator = NewObject<UAnimGenOfflinePoseGenerator>(GetTransientPackage(), GeneratorClass, NAME_None, RF_Transient);
			UAnimGenOfflinePoseGeneratorEditor* Editor = Registry.GetOrCreatePoseGeneratorEditor(Generator);
			if (!Editor || !Editor->SupportsAsyncGeneration())
			{
				Registry.RemovePoseGeneratorEditorInstance(Generator);
				continue;
			}
			ScriptPath.Reset();
			ExtraPythonPaths.Reset();
			Editor->GetInferenceWorkerConfig(ScriptPath, ExtraPythonPaths);
			if (ScriptPath.IsEmpty())
			{
				Registry.RemovePoseGeneratorEditorInstance(Generator);
				continue;
			}
			FWorkerGenerator& WorkerGenerator = OutGenerators.AddDefaulted_GetRef();
			WorkerGenerator.ScriptPath = FPaths::ConvertRelativePathToFull(ScriptPath);
			WorkerGenerator.Generator.Reset(Generator);
			WorkerGenerator.Editor = Editor;
		}
	}

	const TCHAR* GetWorkerStatusName(const FAnimGenOfflineWorkerProcess& Worker)
	{
		switch (Worker.GetStatus())
		{
		case FAnimGenOfflineWorkerProcess::EStatus::Running:
			return TEXT("running");
		case FAnimGenOfflineWorkerProcess::EStatus::Done:
			return TEXT("done");
		case FAnimGenOfflineWorkerProcess::EStatus::Error:
			return TEXT("error");
		case FAnimGenOfflineWorkerProcess::EStatus::Cancelled:
			return TEXT("canceled");
		default:
			return Worker.IsRunning() ? TEXT("idle") : TEXT("not_started");
		}
	}

	// The model state a worker reports with its detail flags. A worker that was never started holds no model.
	EAnimGenOfflineWorkerModelState GetWorkerModelState(const FAnimGenOfflineWorkerProcess* Worker, int32& OutDetailFlags)
	{
		OutDetailFlags = 0;
		if (!Worker)
		{
			return EAnimGenOfflineWorkerModelState::NotLoaded;
		}
		switch (Worker->GetModelState(&OutDetailFlags))
		{
		case FAnimGenOfflineWorkerProcess::EModelState::NotLoaded:
			return EAnimGenOfflineWorkerModelState::NotLoaded;
		case FAnimGenOfflineWorkerProcess::EModelState::Loading:
			return EAnimGenOfflineWorkerModelState::Loading;
		case FAnimGenOfflineWorkerProcess::EModelState::Loaded:
			return EAnimGenOfflineWorkerModelState::Loaded;
		default:
			return EAnimGenOfflineWorkerModelState::NotReported;
		}
	}

	// The status of one worker. Worker is null for a generator whose worker has not been started yet.
	FAnimGenOfflineWorkerStatus MakeWorkerStatus(const FString& ScriptPath, const FWorkerGenerator* WorkerGenerator, const FAnimGenOfflineWorkerProcess* Worker)
	{
		FAnimGenOfflineWorkerStatus Status;
		const UAnimGenOfflinePoseGenerator* Generator = WorkerGenerator ? WorkerGenerator->Generator.Get() : nullptr;
		const UAnimGenOfflinePoseGeneratorEditor* Editor = WorkerGenerator ? WorkerGenerator->Editor : nullptr;
		const bool bRunning = Worker && Worker->IsRunning();
		const int32 StatusCode = Worker ? Worker->GetStatusCode() : 0;

		FString StatusText;
		if (Worker && bRunning)
		{
			if (StatusCode == FAnimGenOfflineWorkerProcess::InitializingStatusCode)
			{
				StatusText = TEXT("Starting the inference worker");
			}
			else if (Editor && StatusCode != 0)
			{
				StatusText = Editor->GetStatusText(StatusCode).ToString();
			}
			if (StatusText.IsEmpty())
			{
				StatusText = Worker->GetStatus() == FAnimGenOfflineWorkerProcess::EStatus::Running ? TEXT("Generating") : TEXT("Idle");
			}
		}
		else
		{
			StatusText = TEXT("Not running");
		}

		Status.ScriptPath = ScriptPath;
		Status.GeneratorClass = Generator ? Generator->GetClass() : nullptr;
		Status.GeneratorDisplayName = Editor ? Editor->GetGeneratorDisplayName().ToString() : FString();
		Status.Status = Worker ? GetWorkerStatusName(*Worker) : TEXT("not_started");
		Status.StatusText = MoveTemp(StatusText);
		Status.StatusDetail = Worker && bRunning ? Worker->GetStatusDetailText().ToString() : FString();
		Status.VideoMemoryBytes = Worker ? Worker->GetGpuMemoryUsedBytes() : 0;
		Status.ModelState = GetWorkerModelState(Worker, Status.ModelDetailFlags);
		Status.StatusCode = StatusCode;
		Status.Progress = Worker && bRunning ? Worker->GetProgress() : 0.0f;
		Status.bIsRunning = bRunning;
		Status.bIsExiting = Worker && Worker->IsExiting();
		if (Status.bIsExiting)
		{
			Status.StatusText = TEXT("Exiting");
		}
		return Status;
	}

	TSharedRef<FJsonObject> MakeWorkerJson(const FAnimGenOfflineWorkerStatus& Status)
	{
		const TSharedRef<FJsonObject> WorkerObject = MakeShared<FJsonObject>();
		WorkerObject->SetStringField(TEXT("script"), Status.ScriptPath);
		WorkerObject->SetField(TEXT("generator_class"), MakeJsonObjectPath(Status.GeneratorClass.Get()));
		WorkerObject->SetStringField(TEXT("generator_display_name"), Status.GeneratorDisplayName);
		WorkerObject->SetBoolField(TEXT("is_running"), Status.bIsRunning);
		WorkerObject->SetBoolField(TEXT("is_exiting"), Status.bIsExiting);
		WorkerObject->SetStringField(TEXT("model_state"), LexToString(Status.ModelState));
		WorkerObject->SetNumberField(TEXT("model_detail_flags"), Status.ModelDetailFlags);
		if (Status.bIsRunning)
		{
			WorkerObject->SetNumberField(TEXT("vram_bytes"), static_cast<double>(Status.VideoMemoryBytes));
		}
		else
		{
			WorkerObject->SetField(TEXT("vram_bytes"), MakeShared<FJsonValueNull>());
		}
		WorkerObject->SetStringField(TEXT("status"), Status.Status);
		WorkerObject->SetNumberField(TEXT("status_code"), Status.StatusCode);
		WorkerObject->SetStringField(TEXT("status_text"), Status.StatusText);
		WorkerObject->SetStringField(TEXT("status_detail"), Status.StatusDetail);
		WorkerObject->SetNumberField(TEXT("progress"), Status.Progress);
		return WorkerObject;
	}

	// The status of every worker that runs or can start: the workers of the pool first, then the registered generators not started yet.
	bool GatherWorkerStatuses(TArray<FAnimGenOfflineWorkerStatus>& OutStatuses, FString& OutError)
	{
		FAnimGenOfflineRegistry* Registry = GetRegistry();
		if (!Registry)
		{
			OutError = TEXT("the AnimGenOffline module is not loaded");
			return false;
		}
		TArray<FWorkerGenerator> WorkerGenerators;
		GatherWorkerGenerators(*Registry, WorkerGenerators);
		OutStatuses.Reserve(WorkerGenerators.Num());
		const auto FindWorkerGenerator = [&WorkerGenerators](const FString& ScriptPath) -> const FWorkerGenerator*
			{
				for (const FWorkerGenerator& WorkerGenerator : WorkerGenerators)
				{
					if (FPaths::IsSamePath(WorkerGenerator.ScriptPath, ScriptPath))
					{
						return &WorkerGenerator;
					}
				}
				return nullptr;
			};

		if (const FAnimGenOfflineWorkerPool* WorkerPool = FAnimGenOfflineModule::GetWorkerPool())
		{
			WorkerPool->ForEachWorker([&OutStatuses, &FindWorkerGenerator](const FAnimGenOfflineWorkerProcess& Worker)
				{
					const FString ScriptPath = FPaths::ConvertRelativePathToFull(Worker.GetWorkerScriptPath());
					OutStatuses.Add(MakeWorkerStatus(ScriptPath, FindWorkerGenerator(ScriptPath), &Worker));
				});
		}

		// A generator whose worker has not been used yet is listed too, so the caller sees every worker that can start.
		for (const FWorkerGenerator& WorkerGenerator : WorkerGenerators)
		{
			const bool bListed = OutStatuses.ContainsByPredicate([&WorkerGenerator](const FAnimGenOfflineWorkerStatus& Status)
				{
					return FPaths::IsSamePath(Status.ScriptPath, WorkerGenerator.ScriptPath);
				});
			if (!bListed)
			{
				OutStatuses.Add(MakeWorkerStatus(WorkerGenerator.ScriptPath, &WorkerGenerator, nullptr));
			}
		}
		for (const FWorkerGenerator& WorkerGenerator : WorkerGenerators)
		{
			Registry->RemovePoseGeneratorEditorInstance(WorkerGenerator.Generator.Get());
		}

		const FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
		const bool bIsGenerating = Manager && Manager->IsBusy();
		for (FAnimGenOfflineWorkerStatus& Status : OutStatuses)
		{
			Status.bIsGenerating = bIsGenerating;
		}
		return true;
	}
}

const TCHAR* LexToString(EAnimGenOfflineWorkerModelState ModelState)
{
	switch (ModelState)
	{
	case EAnimGenOfflineWorkerModelState::NotLoaded:
		return TEXT("not_loaded");
	case EAnimGenOfflineWorkerModelState::Loading:
		return TEXT("loading");
	case EAnimGenOfflineWorkerModelState::Loaded:
		return TEXT("loaded");
	default:
		return TEXT("not_reported");
	}
}

FString UAnimGenOfflineScriptingSubsystem::GetSettings(bool bIncludeInfo)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TSharedRef<FJsonObject> Settings = SettingsHelpers::MakeSettingsJson();
	if (!bIncludeInfo)
	{
		Settings->RemoveField(SettingsHelpers::InfoField);
	}
	return JsonToString(Settings);
}

FString UAnimGenOfflineScriptingSubsystem::SetSettings(const FString& SettingsJson)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("SetSettings");

	FString Error;
	const TSharedPtr<FJsonObject> Settings = ParseJsonObject(SettingsJson, Error);
	if (!Settings.IsValid())
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("SettingsJson is invalid, %s"), *Error));
		return FString();
	}

	const TCHAR* const GroupNames[] = {SettingsHelpers::EditorSettingsGroup, SettingsHelpers::UserStateGroup, SettingsHelpers::GlobalSettingsGroup};
	TArray<SettingsHelpers::FSettingsEdit> Edits;
	Edits.Reserve(4);
	TArray<FString> UnknownNames;
	UnknownNames.Reserve(Settings->Values.Num());
	FString Name;
	FString GroupedName;
	for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : Settings->Values)
	{
		Name.Reset();
		Name.Append(FStringView(*Pair.Key).Left(SettingsHelpers::MaxSettingNameLength));
		const TCHAR* GroupName = nullptr;
		for (const TCHAR* Candidate : GroupNames)
		{
			if (Name.Equals(Candidate, ESearchCase::IgnoreCase))
			{
				GroupName = Candidate;
				break;
			}
		}
		const TSharedPtr<FJsonObject>* GroupValues = nullptr;
		if (GroupName && Pair.Value.IsValid() && Pair.Value->TryGetObject(GroupValues) && GroupValues && GroupValues->IsValid())
		{
			for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& GroupPair : (*GroupValues)->Values)
			{
				GroupedName.Reset();
				GroupedName.Append(FStringView(*GroupPair.Key).Left(SettingsHelpers::MaxSettingNameLength));
				if (!SettingsHelpers::AddSettingValue(GroupedName, GroupPair.Value, GroupName, Edits, Error))
				{
					UnknownNames.Add(GroupedName);
				}
			}
			continue;
		}
		if (Name.Equals(SettingsHelpers::InfoField, ESearchCase::IgnoreCase) || Name.Equals(SettingsHelpers::ClampedField, ESearchCase::IgnoreCase))
		{
			continue;
		}
		if (!SettingsHelpers::AddSettingValue(Name, Pair.Value, nullptr, Edits, Error))
		{
			UnknownNames.Add(Name);
		}
	}
	if (!Error.IsEmpty())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	if (!UnknownNames.IsEmpty())
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("there is no setting named %s. Call GetSettings for the valid names, which are the keys of editor_settings, user_state and global_settings"),
			*FString::Join(UnknownNames, TEXT(", "))));
		return FString();
	}

	// Every value and every config file is checked before anything changes. Edit conditions are judged only during each import,
	// so a registered setting with one could fail after earlier objects were saved.
	TArray<FName> ChangedProperties;
	TArray<FClampedPropertyValue> ClampedValues;
	TArray<FClampedPropertyValue> EditClampedValues;
	for (const SettingsHelpers::FSettingsEdit& Edit : Edits)
	{
		if (!ValidatePropertiesJson(Edit.SettingsObject, *Edit.Values, Error, Edit.RequiredFlags, &ChangedProperties, &EditClampedValues)
			|| (!ChangedProperties.IsEmpty() && !SettingsHelpers::IsSettingsWritableForUser(Edit.SettingsObject, Error)))
		{
			RaiseScriptError(FunctionName, SettingsHelpers::MakeCallerError(Edit, Error));
			return FString();
		}
		ClampedValues.Append(EditClampedValues);
	}
	FString SaveError;
	for (const SettingsHelpers::FSettingsEdit& Edit : Edits)
	{
		if (!ImportPropertiesFromJson(Edit.SettingsObject, *Edit.Values, FText::GetEmpty(), Error, Edit.RequiredFlags, &ChangedProperties))
		{
			RaiseScriptError(FunctionName, SettingsHelpers::MakeCallerError(Edit, Error));
			return FString();
		}
		FString ObjectSaveError;
		if (!ChangedProperties.IsEmpty() && !SettingsHelpers::SaveSettingsForUser(Edit.SettingsObject, ChangedProperties, ObjectSaveError) && SaveError.IsEmpty())
		{
			SaveError = ObjectSaveError;
		}
	}
	if (GEditor)
	{
		// The draw toggles change what the level viewports show.
		GEditor->RedrawLevelEditingViewports();
	}
	if (!SaveError.IsEmpty())
	{
		RaiseScriptError(FunctionName, SaveError);
		return FString();
	}
	const TSharedRef<FJsonObject> Result = SettingsHelpers::MakeSettingsJson();
	Result->SetArrayField(SettingsHelpers::ClampedField, MakeClampedValuesJson(ClampedValues));
	return JsonToString(Result);
}

void UAnimGenOfflineScriptingSubsystem::SetLiveUpdateEnabled(bool bEnabled)
{
	if (UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>())
	{
		UserState->SetLiveUpdateEnabled(bEnabled);
	}
}

bool UAnimGenOfflineScriptingSubsystem::IsLiveUpdateEnabled()
{
	const UAnimGenOfflineEditorUserState* UserState = GetDefault<UAnimGenOfflineEditorUserState>();
	return UserState && UserState->IsLiveUpdateEnabled();
}

FString UAnimGenOfflineScriptingSubsystem::GetWorkerStatus()
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;

	FString Error;
	TArray<FAnimGenOfflineWorkerStatus> Statuses;
	if (!SettingsHelpers::GatherWorkerStatuses(Statuses, Error))
	{
		RaiseScriptError(TEXT("GetWorkerStatus"), Error);
		return FString();
	}

	TArray<TSharedPtr<FJsonValue>> WorkerValues;
	WorkerValues.Reserve(Statuses.Num());
	uint64 TotalVideoMemoryBytes = 0;
	for (const FAnimGenOfflineWorkerStatus& Status : Statuses)
	{
		TotalVideoMemoryBytes += Status.VideoMemoryBytes;
		WorkerValues.Add(MakeShared<FJsonValueObject>(SettingsHelpers::MakeWorkerJson(Status)));
	}

	// The Statistics entry of the toolbar adds the graphics memory of this editor process to that of the workers.
	FRHIMemoryStats MemoryStats;
	if (GDynamicRHI != nullptr)
	{
		RHIGetMemoryStats(MemoryStats);
	}
	const bool bHasEditorStats = MemoryStats.IsValid();
	const uint64 EditorVideoMemoryBytes = bHasEditorStats ? MemoryStats.UsedLocal : 0;

	const FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
	const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetArrayField(TEXT("workers"), WorkerValues);
	Result->SetNumberField(TEXT("total_vram_bytes"), static_cast<double>(TotalVideoMemoryBytes));
	if (bHasEditorStats)
	{
		Result->SetNumberField(TEXT("editor_vram_bytes"), static_cast<double>(EditorVideoMemoryBytes));
	}
	else
	{
		Result->SetField(TEXT("editor_vram_bytes"), MakeShared<FJsonValueNull>());
	}
	Result->SetNumberField(TEXT("vram_used_bytes"), static_cast<double>(EditorVideoMemoryBytes + TotalVideoMemoryBytes));
	Result->SetBoolField(TEXT("is_generating"), Manager && Manager->IsBusy());
	return JsonToString(Result);
}

bool UAnimGenOfflineScriptingSubsystem::GetWorkerStatuses(TArray<FAnimGenOfflineWorkerStatus>& OutStatuses)
{
	FString Error;
	return UE::AnimGenOffline::Scripting::SettingsHelpers::GatherWorkerStatuses(OutStatuses, Error);
}

bool UAnimGenOfflineScriptingSubsystem::FindWorkerStatusByScript(const FString& WorkerScriptPath, FAnimGenOfflineWorkerStatus& OutStatus)
{
	using namespace UE::AnimGenOffline::Scripting;

	FString Error;
	TArray<FAnimGenOfflineWorkerStatus> Statuses;
	if (WorkerScriptPath.IsEmpty() || !SettingsHelpers::GatherWorkerStatuses(Statuses, Error))
	{
		return false;
	}
	const FString FullScriptPath = FPaths::ConvertRelativePathToFull(WorkerScriptPath);
	for (FAnimGenOfflineWorkerStatus& Status : Statuses)
	{
		if (FPaths::IsSamePath(Status.ScriptPath, FullScriptPath))
		{
			OutStatus = MoveTemp(Status);
			return true;
		}
	}
	return false;
}

bool UAnimGenOfflineScriptingSubsystem::FindWorkerStatusByGeneratorClass(const UClass* PoseGeneratorClass, FAnimGenOfflineWorkerStatus& OutStatus)
{
	using namespace UE::AnimGenOffline::Scripting;

	FString Error;
	TArray<FAnimGenOfflineWorkerStatus> Statuses;
	if (!PoseGeneratorClass || !SettingsHelpers::GatherWorkerStatuses(Statuses, Error))
	{
		return false;
	}
	for (FAnimGenOfflineWorkerStatus& Status : Statuses)
	{
		if (Status.GeneratorClass.Get() == PoseGeneratorClass)
		{
			OutStatus = MoveTemp(Status);
			return true;
		}
	}
	return false;
}

bool UAnimGenOfflineScriptingSubsystem::RunWorkerControlRequest(TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass, const FAnimGenOfflineInferenceInput& Input,
	double TimeoutSeconds, bool bLaunchWorker, FAnimGenOfflineWorkerControlResult& OutResult, FString& OutError)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;

	OutResult = FAnimGenOfflineWorkerControlResult();
	FAnimGenOfflineRegistry* Registry = SettingsHelpers::GetRegistry();
	FAnimGenOfflineWorkerPool* Pool = FAnimGenOfflineModule::GetWorkerPool();
	const FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
	if (!PoseGeneratorClass.Get() || !Registry || !Pool)
	{
		OutError = TEXT("the AnimGenOffline module is not loaded, or no pose generator class was given");
		return false;
	}
	if (Manager && Manager->IsBusy())
	{
		OutError = TEXT("a generation is queued or running, and the worker takes no other request meanwhile. Wait until GetGenerationStatus reports idle");
		return false;
	}

	// The launch configuration is read from a throwaway instance of the class, as the worker status does.
	UAnimGenOfflinePoseGenerator* Generator = NewObject<UAnimGenOfflinePoseGenerator>(GetTransientPackage(), PoseGeneratorClass.Get(), NAME_None, RF_Transient);
	const TStrongObjectPtr<UAnimGenOfflinePoseGenerator> GeneratorGuard(Generator);
	UAnimGenOfflinePoseGeneratorEditor* Editor = Generator ? Registry->GetOrCreatePoseGeneratorEditor(Generator) : nullptr;
	FAnimGenOfflineWorkerLaunchConfig Config;
	if (Editor && Editor->SupportsAsyncGeneration())
	{
		Editor->GetInferenceWorkerConfig(Config.WorkerScriptPath, Config.ExtraPythonPaths);
	}
	if (Generator)
	{
		Registry->RemovePoseGeneratorEditorInstance(Generator);
	}
	if (!Config.IsValid())
	{
		OutError = FString::Printf(TEXT("the pose generator %s runs no inference worker"), *PoseGeneratorClass->GetName());
		return false;
	}

	// A worker the call may not launch is only looked up, so skipping it leaves the pool as it was.
	FAnimGenOfflineWorkerProcess* Worker = bLaunchWorker ? Pool->FindOrAddWorker(Config) : Pool->FindWorker(Config);
	if (!Worker)
	{
		if (!bLaunchWorker)
		{
			return true;
		}
		OutError = FString::Printf(TEXT("the pose generator %s runs no inference worker"), *PoseGeneratorClass->GetName());
		return false;
	}
	// A request that outlasted an earlier wait and has ended since is acknowledged here, without waiting for the next tick.
	Pool->PollAll();
	if (!bLaunchWorker && (!Worker->IsRunning() || Worker->IsExiting()))
	{
		return true;
	}
	if (Worker->IsRunningControlRequest() || Worker->GetStatus() == FAnimGenOfflineWorkerProcess::EStatus::Running)
	{
		OutError = TEXT("the inference worker still runs an earlier request. Call again once GetWorkerStatus reports it idle");
		return false;
	}
	if (!Worker->SubmitControlRequest(Config, Input))
	{
		OutError = TEXT("the inference worker could not be started or took no request, see the output log");
		return false;
	}
	OutResult.bSent = true;

	// The caller blocks here. Polling the pool keeps the pipes of every worker drained, and this worker acknowledges nothing by itself.
	constexpr double MaxTimeoutSeconds = 3600.0;
	constexpr float PollSeconds = 0.02f;
	const double StartSeconds = FPlatformTime::Seconds();
	const double DeadlineSeconds = StartSeconds + FMath::Clamp(TimeoutSeconds, 0.0, MaxTimeoutSeconds);
	FAnimGenOfflineWorkerProcess::EStatus Status = Worker->GetStatus();
	while (Status == FAnimGenOfflineWorkerProcess::EStatus::Running && Worker->IsRunning() && FPlatformTime::Seconds() < DeadlineSeconds)
	{
		FPlatformProcess::Sleep(PollSeconds);
		Pool->PollAll();
		Status = Worker->GetStatus();
	}
	OutResult.Seconds = FPlatformTime::Seconds() - StartSeconds;
	if (Status == FAnimGenOfflineWorkerProcess::EStatus::Running && Worker->IsRunning())
	{
		Worker->DetachControlRequest();
		return true;
	}

	OutResult.bFinished = true;
	const bool bHasResult = Status != FAnimGenOfflineWorkerProcess::EStatus::Cancelled && Worker->ReadControlResult(OutResult.ResultCode, OutResult.ErrorMessage);
	OutResult.bSucceeded = Status == FAnimGenOfflineWorkerProcess::EStatus::Done && bHasResult && OutResult.ResultCode == 0;
	if (!OutResult.bSucceeded && OutResult.ErrorMessage.IsEmpty())
	{
		OutResult.ErrorMessage = Status == FAnimGenOfflineWorkerProcess::EStatus::Cancelled ? TEXT("the request was canceled")
			: (Worker->IsRunning() ? TEXT("the worker failed the request without a message, see the output log") : TEXT("the worker process ended during the request"));
	}
	Worker->FinishControlRequest();
	return true;
}

void UAnimGenOfflineScriptingSubsystem::ShutdownWorkers()
{
	using namespace UE::AnimGenOffline;

	// The queue is emptied first. Stopping the workers only cancels the running job, and the next queued job would start a worker again.
	if (FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager())
	{
		Manager->CancelAll();
	}
	FAnimGenOfflineModule::ShutdownWorkerProcess();
}
