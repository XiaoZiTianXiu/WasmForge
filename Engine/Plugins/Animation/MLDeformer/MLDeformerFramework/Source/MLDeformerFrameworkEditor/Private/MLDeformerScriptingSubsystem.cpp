// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MLDeformerScriptingSubsystem.h"

#include "Algo/Sort.h"
#include "Animation/DebugSkelMeshComponent.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/Skeleton.h"
#include "Animation/MeshDeformer.h"
#include "Animation/MeshDeformerInstance.h"
#include "AssetToolsModule.h"
#include "Async/Async.h"
#include "AsyncFunctionResult/AsyncFunctionResultString.h"
#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "Misc/NamePermissionList.h"
#include "Misc/ScopeExit.h"
#include "ReferenceSkeleton.h"
#include "UObject/StrongObjectPtr.h"
#include "Components/ExternalMorphSet.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/StringView.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Editor/EditorPerformanceSettings.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "SMLDeformerDebugSelectionWidget.h"
#include "GeometryCache.h"
#include "GeometryCacheMeshData.h"
#include "GeometryCacheTrack.h"
#include "Containers/BitArray.h"
#include "FileHelpers.h"
#include "Framework/Application/SlateApplication.h"
#include "ScopedTransaction.h"
#include "HAL/PlatformTime.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "IAssetTools.h"
#include "JsonObjectConverter.h"
#include "Kismet/KismetSystemLibrary.h"
#include "MLDeformerAsset.h"
#include "MLDeformerTrainingControl.h"
#include "HAL/FileManager.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "MLDeformerAssetFactory.h"
#include "MLDeformerComponent.h"
#include "MLDeformerEditorActor.h"
#include "MLDeformerEditorModel.h"
#include "MLDeformerEditorModule.h"
#include "MLDeformerEditorToolkit.h"
#include "MLDeformerGeomCacheHelpers.h"
#include "MLDeformerGeomCacheModel.h"
#include "MLDeformerGeomCacheTrainingInputAnim.h"
#include "MLDeformerGeomCacheVizSettings.h"
#include "MLDeformerInputInfo.h"
#include "MLDeformerModel.h"
#include "MLDeformerModelInstance.h"
#include "MLDeformerModelRegistry.h"
#include "MLDeformerMorphModel.h"
#include "MLDeformerMorphModelEditorModel.h"
#include "MLDeformerMorphModelInstance.h"
#include "MLDeformerPerfCounter.h"
#include "MLDeformerSampler.h"
#include "MLDeformerTestHelpers.h"
#include "MLDeformerTrainingDataProcessorSettings.h"
#include "MLDeformerVizSettings.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/ScopedSlowTask.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Modules/ModuleManager.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "RHIGPUReadback.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "SkeletalMeshDeformerHelpers.h"
#include "SkeletalRenderPublic.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Tools/TrainingDataProcessor/TrainingDataProcessor.h"
#include "UObject/Stack.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MLDeformerScriptingSubsystem)

DEFINE_LOG_CATEGORY_STATIC(LogMLDeformerScripting, Log, All);

namespace UE::MLDeformer::Scripting
{
	namespace ErrorCode
	{
		static const TCHAR* const InvalidArgument = TEXT("InvalidArgument");
		static const TCHAR* const NotFound = TEXT("NotFound");
		static const TCHAR* const NotSupported = TEXT("NotSupported");
		static const TCHAR* const Failed = TEXT("Failed");
	}

	/** Raises a script error prefixed with "[Code:Argument]", which Python gets as an exception and AI tools as an error result. */
	static void RaiseError(const TCHAR* Code, const TCHAR* Argument, const FString& Message)
	{
		const FString FullMessage = FString::Printf(TEXT("[%s:%s] %s"), Code, Argument, *Message);
		if (FFrame::GetThreadLocalTopStackFrame())
		{
			UKismetSystemLibrary::RaiseScriptError(FullMessage);
		}
		else
		{
			UE_LOGF(LogMLDeformerScripting, Error, "%ls", *FullMessage);
		}
	}

	static FString ToJsonString(const TSharedRef<FJsonObject>& Object)
	{
		FString Output;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Output);
		FJsonSerializer::Serialize(Object, Writer);
		return Output;
	}

	static TSharedRef<FJsonObject> MakeErrorObject(const FString& Code, const FString& Message, const FString& PropertyPath = FString())
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetStringField(TEXT("code"), Code);
		Object->SetStringField(TEXT("message"), Message);
		if (!PropertyPath.IsEmpty())
		{
			Object->SetStringField(TEXT("property_path"), PropertyPath);
		}
		return Object;
	}

	static bool ValidateAsset(UMLDeformerAsset* Asset, const TCHAR* Argument)
	{
		if (!Asset)
		{
			RaiseError(ErrorCode::InvalidArgument, Argument, TEXT("Asset is null."));
			return false;
		}
		if (!Asset->GetModel())
		{
			RaiseError(ErrorCode::InvalidArgument, Argument, FString::Printf(TEXT("Asset '%s' has no model."), *Asset->GetPathName()));
			return false;
		}
		return true;
	}

	static bool CanAccessAsset(const UObject* Object, bool bWrite, FString& OutError)
	{
		if (!Object)
		{
			OutError = TEXT("The requested asset is unavailable.");
			return false;
		}
		if (Object->GetOutermost() == GetTransientPackage())
		{
			return true;
		}
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		const FString PackagePath = Object->GetOutermost()->GetName();
		if (!AssetTools.GetFolderPermissionList()->PassesStartsWithFilter(PackagePath) ||
			(bWrite && !AssetTools.AllPassWritableFolderFilter({PackagePath})))
		{
			OutError = TEXT("The asset folder does not permit this operation.");
			return false;
		}
		return true;
	}

	struct FTrainingDataGeneration
	{
		TStrongObjectPtr<UMLDeformerAsset> Asset;
		TStrongObjectPtr<UMLDeformerTrainingDataProcessorSettings> Settings;
		TStrongObjectPtr<USkeleton> Skeleton;
		TStrongObjectPtr<UAnimSequence> Output;
		TStrongObjectPtr<UAsyncFunctionResultString> Result;
		TrainingDataProcessor::FTrainingDataProcessor Processor;
		TFuture<bool> Processing;
		FReferenceSkeleton RefSkeleton;
		double StartTime = FPlatformTime::Seconds();
		bool bSaveOutput = false;
	};

	static UClass* FindModelClass(const FString& ModelTypeName)
	{
		FMLDeformerEditorModule& EditorModule = FModuleManager::LoadModuleChecked<FMLDeformerEditorModule>("MLDeformerFrameworkEditor");
		for (const TPair<UClass*, FOnGetEditorModelInstance>& Pair : EditorModule.GetModelRegistry().GetRegisteredModels())
		{
			UClass* ModelClass = Pair.Key;
			if (ModelClass && (ModelClass->GetName() == ModelTypeName || ModelClass->GetPathName() == ModelTypeName))
			{
				return ModelClass;
			}
		}
		return nullptr;
	}

	static bool IsGeneratedDataProperty(const FProperty* Property)
	{
		static const TSet<FName> SettingsContainers =
		{
			FName("BoneIncludeList"), FName("CurveIncludeList"), FName("BoneGroups"), FName("CurveGroups"),
			FName("BoneMaskInfoMap"), FName("BoneGroupMaskInfoMap")
		};
		static const TSet<FName> GeneratedNames =
		{
			FName("MorphTargetDeltas"), FName("MorphTargetErrors"), FName("MorphTargetErrorOrder"), FName("MorphTargetsMinMaxWeights"),
			FName("CompressedMorphDataSizeInBytes"), FName("UncompressedMorphDataSizeInBytes"), FName("InputInfo"), FName("VertexMap"),
			FName("NumBaseMeshVerts"), FName("NumTargetMeshVerts"), FName("TrainingDataProcessorSettings"), FName("VizSettings")
		};
		if (Property->HasAnyPropertyFlags(CPF_Deprecated | CPF_Transient | CPF_EditConst))
		{
			return true;
		}
		const bool bContainer = Property->IsA<FArrayProperty>() || Property->IsA<FMapProperty>() || Property->IsA<FSetProperty>();
		if (!Property->HasAnyPropertyFlags(CPF_Edit) &&
			(Property->IsA<FObjectPropertyBase>() || (bContainer && !SettingsContainers.Contains(Property->GetFName()))))
		{
			return true;
		}
		return GeneratedNames.Contains(Property->GetFName());
	}

	static TSharedRef<FJsonObject> ExportObjectSettings(UObject* Object)
	{
		TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		if (!Object)
		{
			return Result;
		}
		for (TFieldIterator<FProperty> It(Object->GetClass()); It; ++It)
		{
			FProperty* Property = *It;
			if (IsGeneratedDataProperty(Property))
			{
				continue;
			}
			const void* ValuePtr = Property->ContainerPtrToValuePtr<void>(Object);
			TSharedPtr<FJsonValue> Value = FJsonObjectConverter::UPropertyToJsonValue(Property, ValuePtr, 0, 0);
			if (Value.IsValid())
			{
				Result->SetField(Property->GetName(), Value);
			}
		}
		return Result;
	}


	static TArray<TSharedPtr<FJsonValue>> GetInactiveModelSettings(const UMLDeformerModel* Model, const FJsonObject& Settings)
	{
		TArray<TSharedPtr<FJsonValue>> Inactive;
		if (!Model)
		{
			return Inactive;
		}
		Inactive.Reserve(Settings.Values.Num());
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Setting : Settings.Values)
		{
			if (!Model->IsSettingActive(FName(*Setting.Key)))
			{
				Inactive.Add(MakeShared<FJsonValueString>(FString(MakeStringView(Setting.Key))));
			}
		}
		return Inactive;
	}


	static TSharedRef<FJsonObject> ExportInputInfo(const UMLDeformerInputInfo* InputInfo)
	{
		TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		Result->SetBoolField(TEXT("available"), InputInfo != nullptr);
		if (!InputInfo)
		{
			return Result;
		}
		Result->SetStringField(TEXT("class"), InputInfo->GetClass()->GetName());
		TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> Omitted;
		for (TFieldIterator<FProperty> PropertyIterator(InputInfo->GetClass()); PropertyIterator; ++PropertyIterator)
		{
			FProperty* Property = *PropertyIterator;
			if (Property->HasAnyPropertyFlags(CPF_Deprecated | CPF_Transient))
			{
				continue;
			}
			const void* Value = Property->ContainerPtrToValuePtr<void>(InputInfo);
			if (Property->GetFName() == FName("InputItemMaskBuffer"))
			{
				TSharedRef<FJsonObject> Field = MakeShared<FJsonObject>();
				Field->SetStringField(TEXT("property"), Property->GetName());
				Field->SetStringField(TEXT("reason"), TEXT("Per-vertex mask data is omitted from this input summary."));
				const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property);
				if (ArrayProperty)
				{
					Field->SetNumberField(TEXT("num_values"), FScriptArrayHelper(ArrayProperty, Value).Num());
				}
				Omitted.Add(MakeShared<FJsonValueObject>(Field));
				continue;
			}
			TSharedPtr<FJsonValue> JsonValue = FJsonObjectConverter::UPropertyToJsonValue(Property, Value, 0, 0);
			if (JsonValue)
			{
				Properties->SetField(Property->GetName(), JsonValue);
			}
			else
			{
				Omitted.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("InputInfoPropertyInaccessible"),
					TEXT("The input info property cannot be represented as JSON."), Property->GetName())));
			}
		}
		Result->SetObjectField(TEXT("properties"), Properties);
		Result->SetArrayField(TEXT("omitted_fields"), Omitted);
		return Result;
	}

	static TSharedRef<FJsonObject> BuildTrainingInputReport(const UMLDeformerModel* Model, const UMLDeformerInputInfo* EditorInputInfo)
	{
		TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		if (!Model)
		{
			return Result;
		}
		const UMLDeformerInputInfo* StoredInputInfo = Model->GetInputInfo();
		const TSharedRef<FJsonObject> Stored = ExportInputInfo(StoredInputInfo);
		const TSharedRef<FJsonObject> Current = ExportInputInfo(EditorInputInfo);
		Result->SetBoolField(TEXT("is_trained"), Model->IsTrained());
		Result->SetObjectField(TEXT("stored_input_info"), Stored);
		Result->SetObjectField(TEXT("effective_editor_input_info"), Current);
		Result->SetBoolField(TEXT("training_dataset_history_available"), false);
		Result->SetStringField(TEXT("history_limit"), TEXT("InputInfo does not retain a complete training animation/cache, frame-range or hyperparameter history."));
		const TSharedPtr<FJsonObject>* StoredProperties = nullptr;
		const TSharedPtr<FJsonObject>* CurrentProperties = nullptr;
		TArray<TSharedPtr<FJsonValue>> Differences;
		bool bActiveDifference = false;
		if (Stored->TryGetObjectField(TEXT("properties"), StoredProperties) && StoredProperties && *StoredProperties &&
			Current->TryGetObjectField(TEXT("properties"), CurrentProperties) && CurrentProperties && *CurrentProperties)
		{
			for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Property : (*CurrentProperties)->Values)
			{
				const TSharedPtr<FJsonValue> StoredValue = (*StoredProperties)->TryGetField(Property.Key);
				if (Property.Value && (!StoredValue || !FJsonValue::CompareEqual(*StoredValue, *Property.Value)))
				{
					const bool bActive = Model->IsSettingActive(FName(*Property.Key));
					TSharedRef<FJsonObject> Difference = MakeShared<FJsonObject>();
					Difference->SetStringField(TEXT("property_path"), Property.Key);
					Difference->SetBoolField(TEXT("active_in_current_configuration"), bActive);
					Difference->SetField(TEXT("stored"), StoredValue ? StoredValue : MakeShared<FJsonValueNull>());
					Difference->SetField(TEXT("current"), Property.Value);
					Differences.Add(MakeShared<FJsonValueObject>(Difference));
					bActiveDifference |= bActive;
				}
			}
		}
		Result->SetArrayField(TEXT("differences"), Differences);
		Result->SetBoolField(TEXT("matches_current_effective_input_info"), StoredInputInfo && EditorInputInfo && !bActiveDifference);
		return Result;
	}

	static FProperty* FindPropertyCaseInsensitive(UStruct* Class, FStringView Name)
	{
		for (TFieldIterator<FProperty> It(Class); It; ++It)
		{
			if (MakeStringView(It->GetName()).Equals(Name, ESearchCase::IgnoreCase))
			{
				return *It;
			}
		}
		return nullptr;
	}

	static bool HasCompatibleJsonType(const FProperty* Property, const TSharedPtr<FJsonValue>& Value)
	{
		if (!Property || !Value)
		{
			return false;
		}
		const FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property);
		const FNumericProperty* NumericProperty = CastField<FNumericProperty>(Property);
		const UEnum* Enum = EnumProperty ? EnumProperty->GetEnum() :
			(NumericProperty ? NumericProperty->GetIntPropertyEnum() : nullptr);
		if (Enum)
		{
			FString Name;
			return Value->TryGetString(Name) && Enum->GetValueByNameString(Name) != INDEX_NONE;
		}
		if (NumericProperty)
		{
			double Number = 0.0;
			return Value->Type == EJson::Number && Value->TryGetNumber(Number) && FMath::IsFinite(Number) &&
				(!Property->IsA<FFloatProperty>() || FMath::Abs(Number) <= MAX_flt) &&
				(!NumericProperty->IsInteger() || (Number == FMath::FloorToDouble(Number) && NumericProperty->CanHoldValue(Number)));
		}
		if (Property->IsA<FBoolProperty>())
		{
			return Value->Type == EJson::Boolean;
		}
		if (Property->IsA<FObjectPropertyBase>() || Property->IsA<FSoftObjectProperty>())
		{
			return Value->Type == EJson::String || Value->Type == EJson::Null;
		}
		if (Property->IsA<FStrProperty>() || Property->IsA<FNameProperty>() || Property->IsA<FTextProperty>())
		{
			return Value->Type == EJson::String;
		}
		const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property);
		const FSetProperty* SetProperty = CastField<FSetProperty>(Property);
		if (ArrayProperty || SetProperty)
		{
			const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
			if (!Value->TryGetArray(Values) || !Values)
			{
				return false;
			}
			const FProperty* Element = ArrayProperty ? ArrayProperty->Inner : SetProperty->ElementProp;
			for (const TSharedPtr<FJsonValue>& Entry : *Values)
			{
				if (!HasCompatibleJsonType(Element, Entry))
				{
					return false;
				}
			}
			return true;
		}
		const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
		const FMapProperty* MapProperty = CastField<FMapProperty>(Property);
		if (StructProperty || MapProperty)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!Value->TryGetObject(Object) || !Object || !*Object)
			{
				return false;
			}
			for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : (*Object)->Values)
			{
				const FProperty* Member = StructProperty ? FindPropertyCaseInsensitive(StructProperty->Struct, MakeStringView(Pair.Key)) : MapProperty->ValueProp;
				if (!HasCompatibleJsonType(Member, Pair.Value))
				{
					return false;
				}
			}
			return true;
		}
		return false;
	}

	static void NotifyPropertyChanged(UMLDeformerModel* Model, FProperty* Property)
	{
		FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet);
		Model->PostEditChangeProperty(Event);
	}

	/** Turns a package path such as /Game/Foo/Bar into the object path /Game/Foo/Bar.Bar that object and soft object properties import. */
	static TSharedPtr<FJsonValue> NormalizeObjectPaths(const FProperty* Property, const TSharedPtr<FJsonValue>& Value)
	{
		if (!Value.IsValid() || !Property)
		{
			return Value;
		}
		if (Property->IsA<FObjectPropertyBase>() || Property->IsA<FSoftObjectProperty>())
		{
			FString Path;
			if (Value->TryGetString(Path) && !Path.IsEmpty() && !Path.Contains(TEXT(".")) && !Path.Equals(TEXT("None"), ESearchCase::IgnoreCase))
			{
				const UObject* Object = LoadObject<UObject>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
				if (Object)
				{
					return MakeShared<FJsonValueString>(Object->GetPathName());
				}
				FString ObjectName = FPackageName::GetShortName(Path);
				return MakeShared<FJsonValueString>(Path + TEXT(".") + ObjectName);
			}
			return Value;
		}
		if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
		{
			const TArray<TSharedPtr<FJsonValue>>* Elements = nullptr;
			if (Value->TryGetArray(Elements))
			{
				TArray<TSharedPtr<FJsonValue>> Normalized;
				Normalized.Reserve(Elements->Num());
				for (const TSharedPtr<FJsonValue>& Element : *Elements)
				{
					Normalized.Add(NormalizeObjectPaths(ArrayProperty->Inner, Element));
				}
				return MakeShared<FJsonValueArray>(Normalized);
			}
			return Value;
		}
		if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (Value->TryGetObject(Object) && Object->IsValid())
			{
				TSharedRef<FJsonObject> Normalized = MakeShared<FJsonObject>();
				for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : (*Object)->Values)
				{
					const FString Key(Pair.Key);
					FProperty* Field = nullptr;
					for (TFieldIterator<FProperty> It(StructProperty->Struct); It; ++It)
					{
						if (It->GetName().Equals(Key, ESearchCase::IgnoreCase))
						{
							Field = *It;
							break;
						}
					}
					Normalized->SetField(Field ? Field->GetName() : Key, Field ? NormalizeObjectPaths(Field, Pair.Value) : Pair.Value);
				}
				return MakeShared<FJsonValueObject>(Normalized);
			}
			return Value;
		}
		return Value;
	}

	/**
	 * Checks that every non-empty object or soft object path in an already normalized Value loads an object of the property's class, since
	 * FJsonObjectConverter imports an unresolvable or wrongly typed path as null without reporting it. Null, empty and None clear a reference on purpose.
	 */
	static bool ResolveObjectReferences(const FProperty* Property, const TSharedPtr<FJsonValue>& Value, FString& OutError)
	{
		if (!Value.IsValid() || !Property)
		{
			return true;
		}
		if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Property))
		{
			FString Path;
			if (!Value->TryGetString(Path) || Path.IsEmpty() || Path.Equals(TEXT("None"), ESearchCase::IgnoreCase))
			{
				return true;
			}
			const UClass* ExpectedClass = ObjectProperty->PropertyClass ? ObjectProperty->PropertyClass.Get() : UObject::StaticClass();
			const UObject* Object = LoadObject<UObject>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!Object)
			{
				OutError = FString::Printf(TEXT("no %s could be loaded from '%s'."), *ExpectedClass->GetName(), *Path);
				return false;
			}
			if (!Object->IsA(ExpectedClass))
			{
				OutError = FString::Printf(TEXT("'%s' is a %s, but a %s is required."), *Path, *Object->GetClass()->GetName(), *ExpectedClass->GetName());
				return false;
			}
			return true;
		}
		if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
		{
			const TArray<TSharedPtr<FJsonValue>>* Elements = nullptr;
			if (Value->TryGetArray(Elements))
			{
				for (const TSharedPtr<FJsonValue>& Element : *Elements)
				{
					if (!ResolveObjectReferences(ArrayProperty->Inner, Element, OutError))
					{
						return false;
					}
				}
			}
			return true;
		}
		if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!Value->TryGetObject(Object) || !Object || !*Object)
			{
				return true;
			}
			for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : (*Object)->Values)
			{
				const FProperty* Field = FindPropertyCaseInsensitive(StructProperty->Struct, MakeStringView(Pair.Key));
				if (Field && !ResolveObjectReferences(Field, Pair.Value, OutError))
				{
					return false;
				}
			}
			return true;
		}
		return true;
	}

	static bool ImportProperty(UObject* Target, UMLDeformerModel* NotifyModel, FProperty* Property, const TSharedPtr<FJsonValue>& InValue, FString& OutError)
	{
		const TSharedPtr<FJsonValue> Value = NormalizeObjectPaths(Property, InValue);
		if (!ResolveObjectReferences(Property, Value, OutError))
		{
			return false;
		}
		void* ValuePtr = Property->ContainerPtrToValuePtr<void>(Target);
		Target->PreEditChange(Property);
		FText FailReason;
		if (!FJsonObjectConverter::JsonValueToUProperty(Value, Property, ValuePtr, 0, 0, false, &FailReason))
		{
			OutError = FailReason.ToString();
			return false;
		}
		NotifyPropertyChanged(NotifyModel, Property);
		return true;
	}

	static TArray<FBoneReference> MakeBoneReferences(const TArray<TSharedPtr<FJsonValue>>& Names)
	{
		TArray<FBoneReference> Result;
		Result.Reserve(Names.Num());
		for (const TSharedPtr<FJsonValue>& Name : Names)
		{
			FString BoneName;
			if (Name.IsValid() && Name->TryGetString(BoneName))
			{
				FBoneReference& Reference = Result.AddDefaulted_GetRef();
				Reference.BoneName = FName(*BoneName);
			}
		}
		return Result;
	}

	static double CyclesToMicroseconds(int32 Cycles)
	{
		return static_cast<double>(Cycles) * FPlatformTime::GetSecondsPerCycle() * 1000000.0;
	}

	static void AddErrorIfAny(TArray<TSharedPtr<FJsonValue>>& Errors, const TCHAR* Code, const FText& Text, const FString& PropertyPath = FString())
	{
		if (!Text.IsEmpty())
		{
			Errors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(Code, Text.ToString(), PropertyPath)));
		}
	}

	static TSharedRef<FJsonObject> MakeDistributionObject(TArray<float>& Values, double Sum, double SumSquares, double MaxValue)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		const int32 Count = Values.Num();
		Object->SetNumberField(TEXT("count"), Count);
		if (Count == 0)
		{
			return Object;
		}
		Algo::Sort(Values);
		const auto Percentile = [&Values, Count](double Fraction)
		{
			const int32 Index = FMath::Clamp(static_cast<int32>(Fraction * (Count - 1)), 0, Count - 1);
			return static_cast<double>(Values[Index]);
		};
		Object->SetNumberField(TEXT("mean"), Sum / Count);
		Object->SetNumberField(TEXT("rms"), FMath::Sqrt(SumSquares / Count));
		Object->SetNumberField(TEXT("max"), MaxValue);
		Object->SetNumberField(TEXT("p50"), Percentile(0.5));
		Object->SetNumberField(TEXT("p90"), Percentile(0.9));
		Object->SetNumberField(TEXT("p99"), Percentile(0.99));
		return Object;
	}

	struct FOutlierRecord
	{
		int32 Frame = 0;
		int32 Vertex = 0;
		float Error = 0.0f;
		float GroundTruthLength = 0.0f;
		float PredictedLength = 0.0f;
	};

	/** Reads the deformer graph output buffers of a skeletal mesh component back from the GPU. Returns false when no deformer wrote them. */
	static bool ReadbackDeformerOutput(USkeletalMeshComponent* Component, int32 LODIndex, TArray<FVector3f>& OutPositions, TArray<FVector3f>& OutNormals, TArray<FVector3f>& OutTangents, FString& OutError)
	{
		FSkeletalMeshObject* MeshObject = Component->MeshObject;
		if (!MeshObject)
		{
			OutError = TEXT("The component has no render mesh object; it has not been registered or rendered yet.");
			return false;
		}
		if (MeshObject->IsNaniteMesh())
		{
			OutError = TEXT("Deformer output readback is not supported for Nanite skeletal meshes.");
			return false;
		}
		const FSkeletalMeshRenderData& RenderData = MeshObject->GetSkeletalMeshRenderData();
		if (!RenderData.LODRenderData.IsValidIndex(LODIndex))
		{
			OutError = FString::Printf(TEXT("LOD %d does not exist."), LODIndex);
			return false;
		}
		const uint32 NumVertices = RenderData.LODRenderData[LODIndex].GetNumVertices();
		TArray<uint8> PositionBytes;
		TArray<uint8> TangentBytes;
		bool bHasPositions = false;
		bool bHasTangents = false;
		ENQUEUE_RENDER_COMMAND(MLDeformerScriptingReadback)(
			[MeshObject, LODIndex, &PositionBytes, &TangentBytes, &bHasPositions, &bHasTangents](FRHICommandListImmediate& RHICmdList)
			{
				FRDGBuilder GraphBuilder(RHICmdList);
				FRDGBuffer* PositionBuffer = FSkeletalMeshDeformerHelpers::GetAllocatedPositionBuffer(GraphBuilder, MeshObject, LODIndex);
				FRDGBuffer* TangentBuffer = FSkeletalMeshDeformerHelpers::GetAllocatedTangentBuffer(GraphBuilder, MeshObject, LODIndex);
				FRHIGPUBufferReadback PositionReadback(TEXT("MLDeformerScriptingPositionReadback"));
				FRHIGPUBufferReadback TangentReadback(TEXT("MLDeformerScriptingTangentReadback"));
				uint32 PositionSize = 0;
				uint32 TangentSize = 0;
				if (PositionBuffer)
				{
					PositionSize = PositionBuffer->Desc.GetSize();
					AddEnqueueCopyPass(GraphBuilder, &PositionReadback, PositionBuffer, PositionSize);
				}
				if (TangentBuffer)
				{
					TangentSize = TangentBuffer->Desc.GetSize();
					AddEnqueueCopyPass(GraphBuilder, &TangentReadback, TangentBuffer, TangentSize);
				}
				GraphBuilder.Execute();
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				if (PositionBuffer && PositionReadback.IsReady())
				{
					const void* Data = PositionReadback.Lock(PositionSize);
					if (Data)
					{
						PositionBytes.SetNumUninitialized(PositionSize);
						FMemory::Memcpy(PositionBytes.GetData(), Data, PositionSize);
						bHasPositions = true;
					}
					PositionReadback.Unlock();
				}
				if (TangentBuffer && TangentReadback.IsReady())
				{
					const void* Data = TangentReadback.Lock(TangentSize);
					if (Data)
					{
						TangentBytes.SetNumUninitialized(TangentSize);
						FMemory::Memcpy(TangentBytes.GetData(), Data, TangentSize);
						bHasTangents = true;
					}
					TangentReadback.Unlock();
				}
			});
		FlushRenderingCommands();

		if (!bHasPositions && !bHasTangents)
		{
			OutError = TEXT("No deformer output buffers are allocated for this component; it has not been rendered with a deformer graph.");
			return false;
		}
		if (bHasPositions)
		{
			const uint32 Count = FMath::Min<uint32>(NumVertices, PositionBytes.Num() / sizeof(FVector3f));
			OutPositions.SetNumUninitialized(Count);
			FMemory::Memcpy(OutPositions.GetData(), PositionBytes.GetData(), Count * sizeof(FVector3f));
		}
		if (bHasTangents)
		{
			// Two packed 16 bit signed normalized vectors per vertex: TangentX followed by TangentZ.
			const uint32 BytesPerVertex = 16;
			const uint32 Count = FMath::Min<uint32>(NumVertices, TangentBytes.Num() / BytesPerVertex);
			OutNormals.SetNumUninitialized(Count);
			OutTangents.SetNumUninitialized(Count);
			const int16* Packed = reinterpret_cast<const int16*>(TangentBytes.GetData());
			const float Scale = 1.0f / 32767.0f;
			for (uint32 VertexIndex = 0; VertexIndex < Count; ++VertexIndex)
			{
				const int16* VertexData = Packed + VertexIndex * 8;
				OutTangents[VertexIndex] = FVector3f(VertexData[0] * Scale, VertexData[1] * Scale, VertexData[2] * Scale);
				OutNormals[VertexIndex] = FVector3f(VertexData[4] * Scale, VertexData[5] * Scale, VertexData[6] * Scale);
			}
		}
		return true;
	}

	static TSharedRef<FJsonObject> SummarizeVectors(const TArray<FVector3f>& Vectors, bool bReportLength)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		int32 NumFinite = 0;
		double MinLength = TNumericLimits<double>::Max();
		double MaxLength = 0.0;
		FVector3f Mean = FVector3f::ZeroVector;
		for (const FVector3f& Vector : Vectors)
		{
			if (!Vector.ContainsNaN())
			{
				++NumFinite;
				Mean += Vector;
				if (bReportLength)
				{
					const double Length = Vector.Length();
					MinLength = FMath::Min(MinLength, Length);
					MaxLength = FMath::Max(MaxLength, Length);
				}
			}
		}
		Object->SetNumberField(TEXT("count"), Vectors.Num());
		Object->SetNumberField(TEXT("finite_count"), NumFinite);
		if (NumFinite > 0)
		{
			Mean /= static_cast<float>(NumFinite);
			TArray<TSharedPtr<FJsonValue>> MeanArray = { MakeShared<FJsonValueNumber>(Mean.X), MakeShared<FJsonValueNumber>(Mean.Y), MakeShared<FJsonValueNumber>(Mean.Z) };
			Object->SetArrayField(TEXT("mean"), MeanArray);
			if (bReportLength)
			{
				Object->SetNumberField(TEXT("min_length"), MinLength);
				Object->SetNumberField(TEXT("max_length"), MaxLength);
			}
		}
		return Object;
	}

	static bool WriteVectorsToFile(const FString& FilePath, const TArray<FVector3f>& Positions, const TArray<FVector3f>& Normals, const TArray<FVector3f>& Tangents)
	{
		TArray<uint8> Bytes;
		const int32 Header[4] = { 0x4D4C4431, Positions.Num(), Normals.Num(), Tangents.Num() };
		Bytes.Append(reinterpret_cast<const uint8*>(Header), sizeof(Header));
		Bytes.Append(reinterpret_cast<const uint8*>(Positions.GetData()), Positions.Num() * sizeof(FVector3f));
		Bytes.Append(reinterpret_cast<const uint8*>(Normals.GetData()), Normals.Num() * sizeof(FVector3f));
		Bytes.Append(reinterpret_cast<const uint8*>(Tangents.GetData()), Tangents.Num() * sizeof(FVector3f));
		return FFileHelper::SaveArrayToFile(Bytes, *FilePath);
	}

	static void PoseTestActor(FMLDeformerEditorModel* EditorModel, int32 Frame)
	{
		FMLDeformerEditorActor* TestActor = EditorModel->FindEditorActor(ActorID_Test_MLDeformed);
		if (!TestActor)
		{
			return;
		}
		const double Time = EditorModel->GetTestTimeAtFrame(Frame);
		TestActor->SetPlayPosition(static_cast<float>(Time), true);
		USkeletalMeshComponent* SkelMeshComponent = TestActor->GetSkeletalMeshComponent();
		if (SkelMeshComponent)
		{
			SkelMeshComponent->TickAnimation(0.0f, false);
			SkelMeshComponent->RefreshBoneTransforms(nullptr);
			SkelMeshComponent->MarkRenderDynamicDataDirty();
		}
		UActorComponent* MLComponent = TestActor->GetMLDeformerComponent();
		if (MLComponent)
		{
			MLComponent->TickComponent(0.0f, LEVELTICK_All, nullptr);
		}
	}

	static UAnimSequence* SetTestAnimation(FMLDeformerEditorToolkit* Toolkit, FMLDeformerEditorModel* EditorModel, const FString& AnimSequencePath)
	{
		UMLDeformerModel* Model = EditorModel->GetModel();
		if (!Model)
		{
			return nullptr;
		}
		UMLDeformerVizSettings* VizSettings = Model->GetVizSettings();
		if (!VizSettings)
		{
			return nullptr;
		}
		UAnimSequence* PreviousAnim = VizSettings->GetTestAnimSequence();
		if (!AnimSequencePath.IsEmpty())
		{
			UAnimSequence* Anim = LoadObject<UAnimSequence>(nullptr, *AnimSequencePath);
			if (Anim)
			{
				VizSettings->SetTestAnimSequence(Anim);
				FProperty* Property = FindPropertyCaseInsensitive(VizSettings->GetClass(), TEXT("TestAnimSequence"));
				if (Property)
				{
					NotifyPropertyChanged(Model, Property);
				}
			}
		}
		Toolkit->SwitchVizMode(EMLDeformerVizMode::TestData);
		return PreviousAnim;
	}
}

using namespace UE::MLDeformer;
using namespace UE::MLDeformer::Scripting;

void UMLDeformerScriptingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ToolsetRegistration = MakeUnique<UE::Toolset::FToolsetRegistration>(StaticClass());
}

void UMLDeformerScriptingSubsystem::Deinitialize()
{
	for (TPair<FString, FJob>& Pair : Jobs)
	{
		if (Pair.Value.TickerHandle.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(Pair.Value.TickerHandle);
		}
	}
	Jobs.Empty();
	if (UnthrottledEditorRequests > 0)
	{
		UnthrottledEditorRequests = 1;
		PopUnthrottledEditor();
	}
	ToolsetRegistration.Reset();
	Super::Deinitialize();
}

void UMLDeformerScriptingSubsystem::PushUnthrottledEditor()
{
	// Background CPU throttling stops the asset editor viewport from ticking and rendering, which stalls profile and readback jobs.
	if (UnthrottledEditorRequests++ == 0)
	{
		UEditorPerformanceSettings* Settings = GetMutableDefault<UEditorPerformanceSettings>();
		if (Settings)
		{
			bSavedThrottleCPUWhenNotForeground = Settings->bThrottleCPUWhenNotForeground;
			Settings->bThrottleCPUWhenNotForeground = false;
		}
	}
}

void UMLDeformerScriptingSubsystem::PopUnthrottledEditor()
{
	if (UnthrottledEditorRequests <= 0)
	{
		return;
	}
	if (--UnthrottledEditorRequests == 0)
	{
		UEditorPerformanceSettings* Settings = GetMutableDefault<UEditorPerformanceSettings>();
		if (Settings)
		{
			Settings->bThrottleCPUWhenNotForeground = bSavedThrottleCPUWhenNotForeground;
		}
	}
}

UObject* UMLDeformerScriptingSubsystem::ResolveToolDispatchTarget() const
{
	return GEditor ? GEditor->GetEditorSubsystem<UMLDeformerScriptingSubsystem>() : nullptr;
}

FString UMLDeformerScriptingSubsystem::ListModelTypes()
{
	FMLDeformerEditorModule& EditorModule = FModuleManager::LoadModuleChecked<FMLDeformerEditorModule>("MLDeformerFrameworkEditor");
	const FMLDeformerEditorModelRegistry& Registry = EditorModule.GetModelRegistry();
	TArray<TSharedPtr<FJsonValue>> Types;
	for (const TPair<UClass*, FOnGetEditorModelInstance>& Pair : Registry.GetRegisteredModels())
	{
		UClass* ModelClass = Pair.Key;
		if (!ModelClass)
		{
			continue;
		}
		TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("name"), ModelClass->GetName());
		Entry->SetStringField(TEXT("class_path"), ModelClass->GetPathName());
		Entry->SetBoolField(TEXT("is_morph_model"), ModelClass->IsChildOf(UMLDeformerMorphModel::StaticClass()));
		Entry->SetBoolField(TEXT("is_geometry_cache_model"), ModelClass->IsChildOf(UMLDeformerGeomCacheModel::StaticClass()));
		Entry->SetBoolField(TEXT("is_default"), ModelClass == Registry.GetHighestPriorityModel());
		Types.Add(MakeShared<FJsonValueObject>(Entry));
	}
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetArrayField(TEXT("model_types"), Types);
	return ToJsonString(Result);
}

UMLDeformerAsset* UMLDeformerScriptingSubsystem::CreateAsset(const FString& PackagePath, const FString& AssetName, const FString& ModelTypeName)
{
	if (PackagePath.IsEmpty() || AssetName.IsEmpty())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("PackagePath"), TEXT("PackagePath and AssetName must not be empty."));
		return nullptr;
	}
	UClass* ModelClass = ModelTypeName.IsEmpty() ? nullptr : FindModelClass(ModelTypeName);
	if (!ModelTypeName.IsEmpty() && !ModelClass)
	{
		RaiseError(ErrorCode::NotFound, TEXT("ModelTypeName"), FString::Printf(TEXT("No ML Deformer model type named '%s' is registered. See ListModelTypes."), *ModelTypeName));
		return nullptr;
	}
	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	UMLDeformerFactory* Factory = NewObject<UMLDeformerFactory>();
	UMLDeformerAsset* Asset = Cast<UMLDeformerAsset>(AssetTools.CreateAsset(AssetName, PackagePath, UMLDeformerAsset::StaticClass(), Factory));
	if (!Asset)
	{
		RaiseError(ErrorCode::Failed, TEXT("AssetName"), FString::Printf(TEXT("Failed to create the asset %s/%s."), *PackagePath, *AssetName));
		return nullptr;
	}
	if (ModelClass && (!Asset->GetModel() || Asset->GetModel()->GetClass() != ModelClass))
	{
		// A brand new asset has no settings to carry over and no open editor to keep in sync, so build the requested model the way
		// the factory does. Going through the asset editor here would assert inside Slate when a commandlet runs this.
		UMLDeformerModel* RequestedModel = NewObject<UMLDeformerModel>(Asset, ModelClass, NAME_None, RF_Transactional);
		check(RequestedModel);
		RequestedModel->Init(Asset);

		// Move the factory's default model out of the package, otherwise saving the asset right away would write it as an orphaned export.
		if (UMLDeformerModel* DefaultModel = Asset->GetModel())
		{
			UPackage* TransientPackage = GetTransientPackage();
			DefaultModel->Rename(*MakeUniqueObjectName(TransientPackage, DefaultModel->GetClass()).ToString(), TransientPackage, REN_DontCreateRedirectors | REN_NonTransactional);
			DefaultModel->MarkAsGarbage();
		}
		Asset->SetModel(RequestedModel);
	}
	UMLDeformerModel* Model = Asset->GetModel();
	if (Model && Model->GetVizSettings() && !Model->GetVizSettings()->GetDeformerGraph())
	{
		FString GraphPath = Model->GetDefaultDeformerGraphAssetPath();
		if (GraphPath.IsEmpty() && Model->IsA<UMLDeformerMorphModel>())
		{
			GraphPath = TEXT("/DeformerGraph/Deformers/DG_LinearBlendSkin_Morph_Cloth");
		}
		if (!GraphPath.IsEmpty() && LoadObject<UMeshDeformer>(nullptr, *GraphPath))
		{
			SetDeformerGraph(Asset, GraphPath);
		}
	}
	return Asset;
}

bool UMLDeformerScriptingSubsystem::SetModelType(UMLDeformerAsset* Asset, const FString& ModelTypeName)
{
	if (!Asset)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Asset"), TEXT("Asset is null."));
		return false;
	}
	UClass* ModelClass = FindModelClass(ModelTypeName);
	if (!ModelClass)
	{
		RaiseError(ErrorCode::NotFound, TEXT("ModelTypeName"), FString::Printf(TEXT("No ML Deformer model type named '%s' is registered. See ListModelTypes."), *ModelTypeName));
		return false;
	}
	const UMLDeformerModel* OldModel = Asset->GetModel();
	if (OldModel && OldModel->GetClass() == ModelClass)
	{
		return true;
	}
	// The toolkit's own switch keeps the editor model, copied base settings and preview scene consistent, with its confirmation suppressed.
	FMLDeformerEditorToolkit* Toolkit = nullptr;
	FMLDeformerEditorModel* EditorModel = GetOrOpenEditorModel(Asset, &Toolkit);
	if (!EditorModel || !Toolkit)
	{
		return false;
	}
	const bool bSwitched = Toolkit->SwitchModelType(ModelClass, true);
	if (bSwitched)
	{
		UMLDeformerModel* Model = Asset->GetModel();
		if (Model && Model->GetVizSettings() && !Model->GetVizSettings()->GetDeformerGraph())
		{
			FString GraphPath = Model->GetDefaultDeformerGraphAssetPath();
			if (GraphPath.IsEmpty() && Model->IsA<UMLDeformerMorphModel>())
			{
				GraphPath = TEXT("/DeformerGraph/Deformers/DG_LinearBlendSkin_Morph_Cloth");
			}
			if (!GraphPath.IsEmpty() && LoadObject<UMeshDeformer>(nullptr, *GraphPath))
			{
				SetDeformerGraph(Asset, GraphPath);
			}
		}
		Asset->MarkPackageDirty();
	}
	return bSwitched;
}

UMLDeformerModel* UMLDeformerScriptingSubsystem::GetModel(UMLDeformerAsset* Asset)
{
	if (!Asset)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Asset"), TEXT("Asset is null."));
		return nullptr;
	}
	return Asset->GetModel();
}

FString UMLDeformerScriptingSubsystem::GetConfiguration(UMLDeformerAsset* Asset)
{
	if (!ValidateAsset(Asset, TEXT("Asset")))
	{
		return FString();
	}
	UMLDeformerModel* Model = Asset->GetModel();
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("asset"), Asset->GetPathName());
	Result->SetStringField(TEXT("model_class"), Model->GetClass()->GetName());
	Result->SetStringField(TEXT("model_object"), Model->GetPathName());
	Result->SetBoolField(TEXT("is_trained"), Model->IsTrained());
	const TSharedRef<FJsonObject> ModelSettings = ExportObjectSettings(Model);
	Result->SetObjectField(TEXT("model"), ModelSettings);
	Result->SetArrayField(TEXT("inactive_model_settings"), GetInactiveModelSettings(Model, *ModelSettings));
	Result->SetObjectField(TEXT("viz_settings"), ExportObjectSettings(Model->GetVizSettings()));
	if (Model->GetVizSettings())
	{
		Result->SetStringField(TEXT("viz_settings_class"), Model->GetVizSettings()->GetClass()->GetName());
	}
	return ToJsonString(Result);
}


FString UMLDeformerScriptingSubsystem::GetTrainingInputInfo(UMLDeformerAsset* Asset)
{
	if (!ValidateAsset(Asset, TEXT("Asset")))
	{
		return FString();
	}
	UMLDeformerModel* Model = Asset->GetModel();
	if (!Model)
	{
		return FString();
	}
	FMLDeformerEditorModel* EditorModel = GetOrOpenEditorModel(Asset, nullptr);
	if (!EditorModel)
	{
		return FString();
	}
	EditorModel->UpdateEditorInputInfo();
	const TSharedRef<FJsonObject> Result = BuildTrainingInputReport(Model, EditorModel->GetEditorInputInfo());
	Result->SetStringField(TEXT("asset"), Asset->GetPathName());
	Result->SetObjectField(TEXT("configured_model"), ExportObjectSettings(Model));
	return ToJsonString(Result);
}

FString UMLDeformerScriptingSubsystem::ApplyConfiguration(UMLDeformerAsset* Asset, const FString& JsonConfig)
{
	if (!Asset || !ValidateAsset(Asset, TEXT("Asset")))
	{
		return FString();
	}
	UMLDeformerModel* Model = Asset->GetModel();
	if (!Model)
	{
		return FString();
	}
	TSharedPtr<FJsonObject> Config;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(JsonConfig), Config) || !Config)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("JsonConfig"), TEXT("Expected a JSON object."));
		return FString();
	}
	const TSharedPtr<FJsonObject>* WrappedModel = nullptr;
	if (Config->TryGetObjectField(TEXT("model"), WrappedModel) && WrappedModel && *WrappedModel)
	{
		TSharedRef<FJsonObject> Flat = MakeShared<FJsonObject>();
		Flat->Values = (*WrappedModel)->Values;
		const TSharedPtr<FJsonValue>* Viz = Config->Values.Find(TEXT("viz_settings"));
		if (Viz)
		{
			Flat->SetField(TEXT("viz_settings"), *Viz);
		}
		Config = Flat;
	}
	struct FPendingProperty
	{
		UObject* Target = nullptr;
		FProperty* Property = nullptr;
		void* Value = nullptr;
		FString Name;
		int32 Order = 0;
	};
	TArray<FPendingProperty> Pending;
	Pending.Reserve(Config->Values.Num() + 32);
	ON_SCOPE_EXIT
	{
		for (FPendingProperty& Item : Pending)
		{
			if (Item.Property && Item.Value)
			{
				Item.Property->DestroyAndFreeValue(Item.Value);
			}
		}
	};
	TArray<TSharedPtr<FJsonValue>> Errors;
	TArray<TSharedPtr<FJsonValue>> Applied;
	const auto Prepare = [&Pending, &Errors, Model](UObject* Target, FStringView Name, const TSharedPtr<FJsonValue>& Input, bool bViz)
	{
		FString Key(Name);
		const bool bBoneAlias = Key == TEXT("bone_include_list");
		const bool bCurveAlias = Key == TEXT("curve_include_list");
		if (bBoneAlias || bCurveAlias)
		{
			Key = bBoneAlias ? TEXT("BoneIncludeList") : TEXT("CurveIncludeList");
		}
		FProperty* Property = Target ? FindPropertyCaseInsensitive(Target->GetClass(), Key) : nullptr;
		const FString QualifiedName = bViz ? TEXT("viz_settings.") + Key : Key;
		if (!Target || !Property || IsGeneratedDataProperty(Property))
		{
			Errors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("UnsupportedProperty"),
				FString::Printf(TEXT("Setting %s is unavailable or not configurable on %s."), *QualifiedName,
					Target ? *Target->GetClass()->GetName() : TEXT("the missing settings object")), QualifiedName)));
			return;
		}
		if (Pending.ContainsByPredicate([Target, Property](const FPendingProperty& Item)
		{
			return Item.Target == Target && Item.Property == Property;
		}))
		{
			Errors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("DuplicateProperty"), QualifiedName)));
			return;
		}
		TSharedPtr<FJsonValue> Value = Input;
		if ((bBoneAlias || bCurveAlias) && Input)
		{
			const TArray<TSharedPtr<FJsonValue>>* Names = nullptr;
			if (!Input->TryGetArray(Names) || !Names)
			{
				Errors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("InvalidValue"), QualifiedName)));
				return;
			}
			TArray<TSharedPtr<FJsonValue>> References;
			References.Reserve(Names->Num());
			for (const TSharedPtr<FJsonValue>& Entry : *Names)
			{
				FString ReferenceName;
				if (!Entry || !Entry->TryGetString(ReferenceName))
				{
					Errors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("InvalidValue"), QualifiedName)));
					return;
				}
				TSharedRef<FJsonObject> Reference = MakeShared<FJsonObject>();
				Reference->SetStringField(bBoneAlias ? TEXT("BoneName") : TEXT("CurveName"), ReferenceName);
				References.Add(MakeShared<FJsonValueObject>(Reference));
			}
			Value = MakeShared<FJsonValueArray>(References);
		}
		if (!HasCompatibleJsonType(Property, Value))
		{
			Errors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("InvalidValue"), QualifiedName + TEXT(": incompatible JSON type or enum value."))));
			return;
		}
		Key = Property->GetName();
		FPendingProperty& Item = Pending.AddDefaulted_GetRef();
		Item.Target = Target;
		Item.Property = Property;
		Item.Name = bViz ? TEXT("viz_settings.") + Property->GetName() : Property->GetName();
		Item.Order = bViz ? 60 : 20;
		if (Key.Equals(TEXT("SkeletalMesh"), ESearchCase::IgnoreCase))
		{
			Item.Order = 0;
		}
		else if (Key.Equals(TEXT("Mode"), ESearchCase::IgnoreCase))
		{
			Item.Order = 10;
		}
		else if (Key.Contains(TEXT("IncludeList")))
		{
			Item.Order = 30;
		}
		else if (Key == TEXT("BoneGroups") || Key == TEXT("CurveGroups"))
		{
			Item.Order = 40;
		}
		else if (Key.Contains(TEXT("MaskInfoMap")))
		{
			Item.Order = 50;
		}
		Item.Value = Property->AllocateAndInitializeValue();
		Property->CopyCompleteValue(Item.Value, Property->ContainerPtrToValuePtr<void>(Target));
		const TSharedPtr<FJsonValue> Normalized = NormalizeObjectPaths(Property, Value);
		FString ReferenceError;
		if (!ResolveObjectReferences(Property, Normalized, ReferenceError))
		{
			Errors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("InvalidValue"), Item.Name + TEXT(": ") + ReferenceError)));
			return;
		}
		FText Failure;
		if (!FJsonObjectConverter::JsonValueToUProperty(Normalized, Property, Item.Value, 0, 0, false, &Failure))
		{
			Errors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("InvalidValue"), Item.Name + TEXT(": ") + Failure.ToString())));
			return;
		}
		if (Target == Model)
		{
			const FString ValueError = Model->GetSettingValueError(Property->GetFName(), Item.Value);
			if (!ValueError.IsEmpty())
			{
				Errors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("UnsupportedValue"), ValueError, Item.Name)));
			}
		}
	};
	for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : Config->Values)
	{
		if (MakeStringView(Pair.Key).Equals(TEXT("viz_settings"), ESearchCase::IgnoreCase))
		{
			const TSharedPtr<FJsonObject>* Viz = nullptr;
			if (!Pair.Value || !Pair.Value->TryGetObject(Viz) || !Viz || !*Viz)
			{
				Errors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("InvalidValue"), TEXT("viz_settings must be an object."))));
				continue;
			}
			for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& VizPair : (*Viz)->Values)
			{
				Prepare(Model->GetVizSettings(), MakeStringView(VizPair.Key), VizPair.Value, true);
			}
		}
		else
		{
			Prepare(Model, MakeStringView(Pair.Key), Pair.Value, false);
		}
	}
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetArrayField(TEXT("errors"), Errors);
	Result->SetBoolField(TEXT("success"), Errors.IsEmpty());
	Result->SetBoolField(TEXT("atomic_validation"), true);
	if (!Errors.IsEmpty())
	{
		Result->SetArrayField(TEXT("applied"), Applied);
		return ToJsonString(Result);
	}
	Pending.Sort([](const FPendingProperty& Left, const FPendingProperty& Right)
	{
		return Left.Order == Right.Order ? Left.Name < Right.Name : Left.Order < Right.Order;
	});
	const TSharedRef<FJsonObject> Before = ExportObjectSettings(Model);
	const TSharedRef<FJsonObject> BeforeViz = ExportObjectSettings(Model->GetVizSettings());
	FScopedTransaction Transaction(NSLOCTEXT("MLDeformerScripting", "ApplyConfiguration", "Configure ML Deformer"));
	Asset->Modify();
	Model->Modify();
	if (Model->GetVizSettings())
	{
		Model->GetVizSettings()->Modify();
	}
	for (const FPendingProperty& Item : Pending)
	{
		if (!Item.Target || !Item.Property || !Item.Value)
		{
			continue;
		}
		void* Destination = Item.Property->ContainerPtrToValuePtr<void>(Item.Target);
		if (!Item.Property->Identical(Destination, Item.Value))
		{
			Item.Target->PreEditChange(Item.Property);
			Item.Property->CopyCompleteValue(Destination, Item.Value);
			NotifyPropertyChanged(Model, Item.Property);
		}
		Applied.Add(MakeShared<FJsonValueString>(Item.Name));
	}
	if (Model->GetSkeletalMesh())
	{
		Model->UpdateNumBaseMeshVertices();
		Model->InitVertexMap();
	}
	Asset->MarkPackageDirty();
	const TSharedRef<FJsonObject> After = ExportObjectSettings(Model);
	TArray<TSharedPtr<FJsonValue>> Changed;
	TArray<TSharedPtr<FJsonValue>> Reset;
	const TSharedRef<FJsonObject> AfterViz = ExportObjectSettings(Model->GetVizSettings());
	const auto RecordChanges = [&Pending, &Changed, &Reset](
		const TSharedRef<FJsonObject>& PreviousSettings,
		const TSharedRef<FJsonObject>& CurrentSettings,
		const FString& Prefix)
	{
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : CurrentSettings->Values)
		{
			const TSharedPtr<FJsonValue> Previous = PreviousSettings->TryGetField(Pair.Key);
			if (!Previous || !Pair.Value || !FJsonValue::CompareEqual(*Previous, *Pair.Value))
			{
				const FString Name = Prefix + Pair.Key;
				Changed.Add(MakeShared<FJsonValueString>(Name));
				if (!Pending.ContainsByPredicate([&Name](const FPendingProperty& Item)
				{
					return Item.Name.Equals(Name, ESearchCase::IgnoreCase);
				}))
				{
					Reset.Add(MakeShared<FJsonValueString>(Name));
				}
			}
		}
	};
	TArray<TSharedPtr<FJsonValue>> Inactive;
	Inactive.Reserve(Pending.Num());
	for (const FPendingProperty& Item : Pending)
	{
		if (Item.Target == Model && Item.Property && !Model->IsSettingActive(Item.Property->GetFName()))
		{
			Inactive.Add(MakeShared<FJsonValueString>(Item.Name));
		}
	}
	Result->SetArrayField(TEXT("inactive_settings"), Inactive);
	RecordChanges(Before, After, FString());
	RecordChanges(BeforeViz, AfterViz, TEXT("viz_settings."));
	Result->SetArrayField(TEXT("applied"), Applied);
	Result->SetArrayField(TEXT("changed"), Changed);
	Result->SetArrayField(TEXT("reset"), Reset);
	Result->SetObjectField(TEXT("configuration"), After);
	Result->SetObjectField(TEXT("viz_settings"), AfterViz);
	return ToJsonString(Result);
}

FMLDeformerEditorModel* UMLDeformerScriptingSubsystem::GetOrOpenEditorModel(UMLDeformerAsset* Asset, FMLDeformerEditorToolkit** OutToolkit)
{
	if (OutToolkit)
	{
		*OutToolkit = nullptr;
	}
	if (!Asset || !GEditor)
	{
		RaiseError(ErrorCode::Failed, TEXT("Asset"), TEXT("The editor is not available."));
		return nullptr;
	}
	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	if (!AssetEditorSubsystem)
	{
		RaiseError(ErrorCode::Failed, TEXT("Asset"), TEXT("The asset editor subsystem is not available."));
		return nullptr;
	}
	FMLDeformerEditorToolkit* Toolkit = static_cast<FMLDeformerEditorToolkit*>(AssetEditorSubsystem->FindEditorForAsset(Asset, false));
	if (!Toolkit)
	{
		// Opening the asset editor asserts inside Slate when no UI exists, as in a -run=pythonscript commandlet, so refuse with a clear error.
		if (!FSlateApplication::IsInitialized())
		{
			RaiseError(ErrorCode::NotSupported, TEXT("Asset"), FString::Printf(TEXT("This operation needs the ML Deformer asset editor for '%s', which requires the editor UI and is unavailable in a commandlet or other headless run."), *Asset->GetPathName()));
			return nullptr;
		}
		Toolkit = FMLDeformerTestHelpers::OpenAssetEditor(Asset);
	}
	if (!Toolkit)
	{
		RaiseError(ErrorCode::Failed, TEXT("Asset"), FString::Printf(TEXT("Could not open the ML Deformer asset editor for '%s'."), *Asset->GetPathName()));
		return nullptr;
	}
	FMLDeformerEditorModel* EditorModel = Toolkit->GetActiveModel();
	if (!EditorModel)
	{
		RaiseError(ErrorCode::Failed, TEXT("Asset"), FString::Printf(TEXT("The asset editor for '%s' has no active model."), *Asset->GetPathName()));
		return nullptr;
	}
	if (OutToolkit)
	{
		*OutToolkit = Toolkit;
	}
	return EditorModel;
}

FString UMLDeformerScriptingSubsystem::AddAnimatedBones(UMLDeformerAsset* Asset)
{
	if (!ValidateAsset(Asset, TEXT("Asset")))
	{
		return FString();
	}
	FMLDeformerEditorModel* EditorModel = GetOrOpenEditorModel(Asset, nullptr);
	if (!EditorModel)
	{
		return FString();
	}
	UMLDeformerModel* Model = Asset->GetModel();
	Model->Modify();
	EditorModel->AddAnimatedBonesToBonesIncludeList();
	FProperty* Property = FindPropertyCaseInsensitive(Model->GetClass(), TEXT("BoneIncludeList"));
	if (Property)
	{
		NotifyPropertyChanged(Model, Property);
	}
	EditorModel->UpdateEditorInputInfo();
	EditorModel->UpdateIsReadyForTrainingState();
	Asset->MarkPackageDirty();

	TArray<TSharedPtr<FJsonValue>> Bones;
	for (const FBoneReference& Bone : Model->GetBoneIncludeList())
	{
		Bones.Add(MakeShared<FJsonValueString>(Bone.BoneName.ToString()));
	}
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetArrayField(TEXT("bone_include_list"), Bones);
	Result->SetNumberField(TEXT("num_bones"), Bones.Num());
	Result->SetBoolField(TEXT("is_ready_for_training"), EditorModel->IsReadyForTraining());
	return ToJsonString(Result);
}

FString UMLDeformerScriptingSubsystem::GetExternalMorphSets(
	USkeletalMeshComponent* Component,
	int32 LOD,
	int32 StartMorph,
	int32 MaxMorphs)
{
	if (!IsValid(Component) || LOD < INDEX_NONE || StartMorph < 0 || MaxMorphs < 1 || MaxMorphs > 4096)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Component/LOD/Range"), TEXT("A live skeletal mesh component, LOD >= -1, nonnegative start and 1 to 4096 morphs are required."));
		return FString();
	}
	const TArray<FExternalMorphSets>& ExternalSets = Component->GetExternalMorphSetsArray();
	if (LOD >= ExternalSets.Num())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("LOD"), TEXT("The requested LOD has no external morph set storage."));
		return FString();
	}
	const int32 FirstLOD = LOD == INDEX_NONE ? 0 : LOD;
	const int32 EndLOD = LOD == INDEX_NONE ? ExternalSets.Num() : LOD + 1;
	TArray<TSharedPtr<FJsonValue>> LODs;
	LODs.Reserve(EndLOD - FirstLOD);
	for (int32 LODIndex = FirstLOD; LODIndex < EndLOD; ++LODIndex)
	{
		const FExternalMorphSets& Sets = ExternalSets[LODIndex];
		const FExternalMorphWeightData* WeightData = Component->IsValidExternalMorphSetLODIndex(LODIndex)
			? &Component->GetExternalMorphWeights(LODIndex) : nullptr;
		TArray<int32> SetIDs;
		Sets.GenerateKeyArray(SetIDs);
		SetIDs.Sort();
		TArray<TSharedPtr<FJsonValue>> SetResults;
		SetResults.Reserve(SetIDs.Num());
		for (int32 SetID : SetIDs)
		{
			const TSharedPtr<FExternalMorphSet>* SetPointer = Sets.Find(SetID);
			const FExternalMorphSet* Set = SetPointer ? SetPointer->Get() : nullptr;
			const FExternalMorphSetWeights* Weights = WeightData ? WeightData->MorphSets.Find(SetID) : nullptr;
			TSharedRef<FJsonObject> SetResult = MakeShared<FJsonObject>();
			SetResult->SetNumberField(TEXT("id"), SetID);
			SetResult->SetStringField(TEXT("name"), Set ? Set->Name.ToString() : FString());
			SetResult->SetBoolField(TEXT("resource_present"), Set != nullptr);
			SetResult->SetNumberField(TEXT("num_morphs"), Set ? Set->MorphBuffers.GetNumMorphs() : 0);
			SetResult->SetBoolField(TEXT("resource_initialized"), Set && Set->MorphBuffers.IsInitialized());
			SetResult->SetBoolField(TEXT("weights_present"), Weights != nullptr);
			SetResult->SetNumberField(TEXT("num_weights"), Weights ? Weights->Weights.Num() : 0);
			SetResult->SetNumberField(TEXT("num_active_morphs"), Weights ? Weights->NumActiveMorphTargets : 0);
			TArray<TSharedPtr<FJsonValue>> WeightValues;
			int32 NumNonfiniteWeights = 0;
			if (Weights)
			{
				if (FMath::IsFinite(Weights->ActiveWeightThreshold))
				{
					SetResult->SetNumberField(TEXT("active_weight_threshold"), Weights->ActiveWeightThreshold);
				}
				const int32 FirstMorph = FMath::Min(StartMorph, Weights->Weights.Num());
				const int32 EndMorph = FirstMorph + FMath::Min(MaxMorphs, Weights->Weights.Num() - FirstMorph);
				WeightValues.Reserve(EndMorph - FirstMorph);
				for (int32 MorphIndex = FirstMorph; MorphIndex < EndMorph; ++MorphIndex)
				{
					const float Weight = Weights->Weights[MorphIndex];
					if (FMath::IsFinite(Weight))
					{
						WeightValues.Add(MakeShared<FJsonValueNumber>(Weight));
					}
					else
					{
						WeightValues.Add(MakeShared<FJsonValueNull>());
						++NumNonfiniteWeights;
					}
				}
				SetResult->SetNumberField(TEXT("start_morph"), FirstMorph);
				SetResult->SetBoolField(TEXT("has_more_weights"), EndMorph < Weights->Weights.Num());
			}
			SetResult->SetNumberField(TEXT("num_nonfinite_sampled_weights"), NumNonfiniteWeights);
			SetResult->SetArrayField(TEXT("weights"), WeightValues);
			SetResults.Add(MakeShared<FJsonValueObject>(SetResult));
		}
		TSharedRef<FJsonObject> LODResult = MakeShared<FJsonObject>();
		LODResult->SetNumberField(TEXT("lod"), LODIndex);
		LODResult->SetArrayField(TEXT("sets"), SetResults);
		LODs.Add(MakeShared<FJsonValueObject>(LODResult));
	}
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("component"), Component->GetPathName());
	Result->SetNumberField(TEXT("predicted_lod"), Component->GetPredictedLODLevel());
	Result->SetStringField(TEXT("snapshot"), TEXT("Current CPU resources and weights. Animation and active counts are not advanced or recomputed."));
	Result->SetArrayField(TEXT("lods"), LODs);
	return ToJsonString(Result);
}

FString UMLDeformerScriptingSubsystem::ValidateComponent(UMLDeformerComponent* Component)
{
	if (!IsValid(Component))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Component"), TEXT("A live ML Deformer component is required."));
		return FString();
	}

	TArray<TSharedPtr<FJsonValue>> Errors;
	TArray<TSharedPtr<FJsonValue>> Warnings;
	Errors.Reserve(12);
	Warnings.Reserve(8);
	const auto AddDiagnostic = [](
		TArray<TSharedPtr<FJsonValue>>& Findings,
		const TCHAR* Code,
		const TCHAR* Message,
		const TCHAR* PropertyPath)
	{
		Findings.Add(MakeShared<FJsonValueObject>(MakeErrorObject(Code, Message, PropertyPath)));
	};

	UMLDeformerAsset* Asset = Component->GetDeformerAsset();
	UMLDeformerModel* Model = Asset ? Asset->GetModel() : nullptr;
	UMLDeformerInputInfo* InputInfo = Model ? Model->GetInputInfo() : nullptr;
	UMLDeformerModelInstance* Instance = Component->GetModelInstance();
	USkeletalMeshComponent* MeshComponent = Component->GetSkeletalMeshComponent();
	USkeletalMesh* Mesh = MeshComponent ? MeshComponent->GetSkeletalMeshAsset() : nullptr;
	const bool bTrained = Model && Model->IsTrained();
	if (!Asset)
	{
		AddDiagnostic(Errors, TEXT("ComponentAssetMissing"), TEXT("No ML Deformer asset is assigned."), TEXT("DeformerAsset"));
	}
	else if (!Model)
	{
		AddDiagnostic(Errors, TEXT("ComponentModelMissing"), TEXT("The assigned asset has no model."), TEXT("DeformerAsset.Model"));
	}
	else if (!bTrained)
	{
		AddDiagnostic(Errors, TEXT("ComponentModelUntrained"), TEXT("The assigned model has no trained payload."), TEXT("DeformerAsset.Model"));
	}
	if (Model && !InputInfo)
	{
		AddDiagnostic(Errors, TEXT("ComponentInputInfoMissing"), TEXT("The model has no runtime input information."), TEXT("DeformerAsset.Model.InputInfo"));
	}
	if (!MeshComponent)
	{
		AddDiagnostic(Errors, TEXT("ComponentMeshBindingMissing"), TEXT("No skeletal mesh component is bound to the ML Deformer component."), TEXT("SkelMeshComponent"));
	}
	else if (!Mesh)
	{
		AddDiagnostic(Errors, TEXT("ComponentSkeletalMeshMissing"), TEXT("The bound component has no skeletal mesh."), TEXT("SkelMeshComponent.SkeletalMesh"));
	}
	if (!IsValid(Instance))
	{
		Instance = nullptr;
		AddDiagnostic(Errors, TEXT("ComponentInstanceMissing"), TEXT("The component has no initialized runtime model instance."), TEXT("ModelInstance"));
	}

	bool bInstanceMatches = false;
	bool bCompatible = false;
	bool bTransformsValid = false;
	bool bDataProviderReady = false;
	bool bPostInitialized = false;
	USkeletalMeshComponent* SourceComponent = nullptr;
	if (Instance)
	{
		bInstanceMatches = Model && Instance->GetModel() == Model && Instance->GetMLDeformerComponent() == Component &&
			Instance->GetSkeletalMeshComponent() == MeshComponent;
		if (!bInstanceMatches)
		{
			AddDiagnostic(Errors, TEXT("ComponentInstanceBindingMismatch"), TEXT("The runtime instance does not match the component's asset or skeletal mesh binding."), TEXT("ModelInstance"));
		}
		if (bInstanceMatches && InputInfo)
		{
			Instance->UpdateCompatibilityStatus(false);
			bCompatible = Instance->IsCompatible();
			const FString& CompatibilityError = Instance->GetCompatibilityErrorText();
			if (!CompatibilityError.IsEmpty())
			{
				Errors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("ComponentIncompatible"), CompatibilityError, TEXT("SkelMeshComponent"))));
			}
			SourceComponent = Instance->GetFinalSkeletalMeshComponent();
			if (SourceComponent && SourceComponent->GetSkeletalMeshAsset())
			{
				if (!InputInfo->IsCompatible(SourceComponent))
				{
					Errors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("ComponentSourceIncompatible"),
						InputInfo->GenerateCompatibilityErrorString(SourceComponent), TEXT("ModelInstance.SourceComponent"))));
				}
				bTransformsValid = Instance->HasValidTransforms();
			}
			bDataProviderReady = Instance->IsValidForDataProvider();
			bPostInitialized = Instance->HasPostInitialized();
			if (!bTransformsValid)
			{
				AddDiagnostic(Warnings, TEXT("ComponentTransformsUnavailable"), TEXT("The current source or leader has no usable pose, or its mesh binding has changed."), TEXT("ModelInstance.SourceComponent"));
			}
			if (!bDataProviderReady)
			{
				AddDiagnostic(Errors, TEXT("ComponentDataProviderNotReady"), TEXT("The model instance is not ready for its deformer graph data provider."), TEXT("ModelInstance"));
			}
		}
	}

	const bool bRegistered = Component->IsRegistered();
	const bool bActive = Component->IsActive();
	const bool bTickEnabled = Component->IsComponentTickEnabled();
	const bool bMeshRegistered = MeshComponent && MeshComponent->IsRegistered();
	const float EffectiveWeight = Component->GetFinalMLDeformerWeight();
	const bool bWeightEnabled = FMath::IsFinite(EffectiveWeight) && EffectiveWeight > 0.0001f;
	const int32 EffectiveLOD = MeshComponent ? MeshComponent->GetPredictedLODLevel() : INDEX_NONE;
	const int32 MaxNumLODs = Model ? Model->GetMaxNumLODs() : 0;
	const bool bLODSupported = EffectiveLOD >= 0 && EffectiveLOD < MaxNumLODs;
	if (!bRegistered || !bMeshRegistered)
	{
		AddDiagnostic(Warnings, TEXT("ComponentNotRegistered"), TEXT("The ML Deformer or its bound skeletal mesh component is not registered."), TEXT("Component"));
	}
	if (!bActive)
	{
		AddDiagnostic(Warnings, TEXT("ComponentInactive"), TEXT("The ML Deformer component is inactive."), TEXT("Component"));
	}
	if (!bTickEnabled)
	{
		AddDiagnostic(Warnings, TEXT("ComponentTickDisabled"), TEXT("The ML Deformer component tick is disabled."), TEXT("PrimaryComponentTick"));
	}
	if (!FMath::IsFinite(EffectiveWeight))
	{
		AddDiagnostic(Errors, TEXT("ComponentWeightInvalid"), TEXT("The effective ML Deformer weight is not finite."), TEXT("Weight"));
	}
	else if (!bWeightEnabled)
	{
		AddDiagnostic(Warnings, TEXT("ComponentWeightDisabled"), TEXT("The effective weight, including console overrides, disables deformation."), TEXT("Weight"));
	}
	if (Model && MeshComponent && !bLODSupported)
	{
		AddDiagnostic(Warnings, TEXT("ComponentLODUnsupported"), TEXT("The current predicted LOD is outside the model's supported LOD range."), TEXT("SkelMeshComponent.PredictedLODLevel"));
	}
	const UMLDeformerMorphModelInstance* MorphInstance = Cast<UMLDeformerMorphModelInstance>(Instance);
	const bool bMorphInstance = MorphInstance != nullptr;
	if (MorphInstance && MeshComponent && bTrained && bLODSupported && bPostInitialized)
	{
		const int32 SetID = MorphInstance->GetExternalMorphSetID();
		if (!MeshComponent->HasExternalMorphSet(EffectiveLOD, SetID))
		{
			AddDiagnostic(Errors, TEXT("ComponentExternalMorphSetMissing"), TEXT("The instance's external morph set is not registered on the current LOD."), TEXT("ModelInstance.ExternalMorphSetID"));
		}
		if (!MorphInstance->FindWeightData(EffectiveLOD))
		{
			AddDiagnostic(Errors, TEXT("ComponentExternalMorphWeightsMissing"), TEXT("The current LOD has no weight storage for the instance's external morph set."), TEXT("ModelInstance.ExternalMorphSetID"));
		}
	}
	if (bMorphInstance && !bPostInitialized)
	{
		AddDiagnostic(Warnings, TEXT("ComponentInitializationPending"), TEXT("The morph instance has not completed resource registration."), TEXT("ModelInstance"));
	}
	if (Model && MeshComponent && !Model->GetDefaultDeformerGraphAssetPath().IsEmpty() && bLODSupported && !MeshComponent->HasMeshDeformer(EffectiveLOD))
	{
		AddDiagnostic(Errors, TEXT("ComponentDeformerGraphMissing"), TEXT("This model requires a mesh deformer, but the bound skeletal mesh component has none."), TEXT("SkelMeshComponent.MeshDeformer"));
	}

	TSharedRef<FJsonObject> Lighting = MakeShared<FJsonObject>();
	const UMLDeformerMorphModel* MorphModel = Cast<UMLDeformerMorphModel>(Model);
	const bool bIncludeNormals = MorphModel && MorphModel->GetIncludeMorphTargetNormals();
	Lighting->SetBoolField(TEXT("include_morph_normals"), bIncludeNormals);
	Lighting->SetBoolField(TEXT("normal_recompute_verified"), false);
	if (bIncludeNormals)
	{
		AddDiagnostic(Warnings, TEXT("ComponentMorphNormalsQuality"), TEXT("Morph normal deltas can reduce lighting quality and use more memory than recomputing normals and tangents from the final deformed surface."), TEXT("DeformerAsset.Model.bIncludeNormals"));
	}
	const auto ReadConsoleInt = [](const TCHAR* Name)
	{
		const IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name);
		return Variable ? Variable->GetInt() : INDEX_NONE;
	};
	const int32 RecomputeTangents = ReadConsoleInt(TEXT("r.SkinCache.RecomputeTangents"));
	Lighting->SetNumberField(TEXT("skin_cache_recompute_tangents"), RecomputeTangents);
	Lighting->SetNumberField(TEXT("skin_cache_compile_shaders"), ReadConsoleInt(TEXT("r.SkinCache.CompileShaders")));
	Lighting->SetNumberField(TEXT("skin_cache_mode"), ReadConsoleInt(TEXT("r.SkinCache.Mode")));
	Lighting->SetNumberField(TEXT("skin_cache_allow"), ReadConsoleInt(TEXT("r.SkinCache.Allow")));
	bool bGraphWritesTangents = false;
	bool bHasActiveGraph = false;
	if (MeshComponent && EffectiveLOD >= 0)
	{
		const UMeshDeformerInstance* GraphInstance = MeshComponent->GetMeshDeformerInstanceForLOD(EffectiveLOD);
		if (GraphInstance)
		{
			bHasActiveGraph = true;
			const EMeshDeformerOutputBuffer Outputs = GraphInstance->GetOutputBuffers();
			bGraphWritesTangents = EnumHasAnyFlags(Outputs, EMeshDeformerOutputBuffer::SkinnedMeshTangents);
			Lighting->SetNumberField(TEXT("graph_output_buffers"), static_cast<uint8>(Outputs));
			if (!bGraphWritesTangents)
			{
				AddDiagnostic(Warnings, TEXT("ComponentGraphTangentsMissing"), TEXT("The active deformer does not declare tangent output. Verify that normals and tangents are updated after its final position deformation."), TEXT("SkelMeshComponent.MeshDeformer"));
			}
		}
	}
	Lighting->SetBoolField(TEXT("has_active_graph"), bHasActiveGraph);
	Lighting->SetBoolField(TEXT("graph_writes_tangents"), bGraphWritesTangents);
	TArray<TSharedPtr<FJsonValue>> Sections;
	const FSkeletalMeshRenderData* RenderData = Mesh ? Mesh->GetResourceForRendering() : nullptr;
	if (MeshComponent && RenderData && RenderData->LODRenderData.IsValidIndex(EffectiveLOD))
	{
		const TArray<FSkelMeshRenderSection>& RenderSections = RenderData->LODRenderData[EffectiveLOD].RenderSections;
		Sections.Reserve(RenderSections.Num());
		Warnings.Reserve(Warnings.Num() + RenderSections.Num() * 2);
		TSet<int32> CheckedMaterialSlots;
		CheckedMaterialSlots.Reserve(RenderSections.Num());
		for (int32 SectionIndex = 0; SectionIndex < RenderSections.Num(); ++SectionIndex)
		{
			const FSkelMeshRenderSection& Section = RenderSections[SectionIndex];
			if (Section.bDisabled)
			{
				continue;
			}
			const FString SectionPath = FString::Printf(TEXT("SkelMeshComponent.LODs[%d].Sections[%d]"), EffectiveLOD, SectionIndex);
			TSharedRef<FJsonObject> SectionResult = MakeShared<FJsonObject>();
			SectionResult->SetNumberField(TEXT("index"), SectionIndex);
			SectionResult->SetNumberField(TEXT("material_slot"), Section.MaterialIndex);
			SectionResult->SetBoolField(TEXT("recompute_tangents"), Section.bRecomputeTangent);
			SectionResult->SetNumberField(TEXT("tangent_mask_channel"), static_cast<uint8>(Section.RecomputeTangentsVertexMaskChannel));
			const UMaterialInterface* Material = MeshComponent->GetMaterial(Section.MaterialIndex);
			SectionResult->SetStringField(TEXT("material"), GetPathNameSafe(Material));
			if (MorphModel && Material)
			{
				const bool bMorphUsage = Material->GetUsageByFlag(MATUSAGE_MorphTargets);
				SectionResult->SetBoolField(TEXT("material_morph_usage"), bMorphUsage);
				if (!bMorphUsage && !CheckedMaterialSlots.Contains(Section.MaterialIndex))
				{
					Warnings.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("ComponentMaterialMorphUsageMissing"),
						TEXT("The material does not enable Used with Morph Targets. Missing shader usage can cause incorrect or black rendering."),
						FString::Printf(TEXT("SkelMeshComponent.Materials[%d]"), Section.MaterialIndex))));
				}
				CheckedMaterialSlots.Add(Section.MaterialIndex);
			}
			if (!bHasActiveGraph && MorphModel && !bIncludeNormals && RecomputeTangents != 1 && !Section.bRecomputeTangent)
			{
				Warnings.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("ComponentNormalUpdateMissing"),
					TEXT("Morph normals are excluded, no active deformer graph is present, and this section does not request tangent recomputation."), SectionPath)));
			}
			else if (!bGraphWritesTangents && Section.bRecomputeTangent && RecomputeTangents == 0)
			{
				Warnings.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("ComponentTangentRecomputeDisabled"),
					TEXT("This section requests tangent recomputation, but r.SkinCache.RecomputeTangents disables it."), SectionPath)));
			}
			Sections.Add(MakeShared<FJsonValueObject>(SectionResult));
		}
	}
	Lighting->SetArrayField(TEXT("sections"), Sections);

	UWorld* World = Component->GetWorld();
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("component"), Component->GetPathName());
	Result->SetStringField(TEXT("actor"), GetPathNameSafe(Component->GetOwner()));
	Result->SetStringField(TEXT("world"), GetPathNameSafe(World));
	Result->SetBoolField(TEXT("is_pie"), World && World->WorldType == EWorldType::PIE);
	Result->SetStringField(TEXT("asset"), GetPathNameSafe(Asset));
	Result->SetStringField(TEXT("model_class"), Model ? Model->GetClass()->GetName() : FString());
	Result->SetStringField(TEXT("skeletal_mesh_component"), GetPathNameSafe(MeshComponent));
	Result->SetStringField(TEXT("skeletal_mesh"), GetPathNameSafe(Mesh));
	Result->SetStringField(TEXT("source_component"), GetPathNameSafe(SourceComponent));
	Result->SetBoolField(TEXT("is_trained"), bTrained);
	Result->SetBoolField(TEXT("is_compatible"), bCompatible);
	Result->SetBoolField(TEXT("is_registered"), bRegistered);
	Result->SetBoolField(TEXT("is_active"), bActive);
	Result->SetBoolField(TEXT("tick_enabled"), bTickEnabled);
	Result->SetBoolField(TEXT("transforms_valid"), bTransformsValid);
	Result->SetBoolField(TEXT("data_provider_ready"), bDataProviderReady);
	Result->SetBoolField(TEXT("post_initialized"), bPostInitialized);
	Result->SetNumberField(TEXT("external_morph_set_id"), MorphInstance ? MorphInstance->GetExternalMorphSetID() : INDEX_NONE);
	if (FMath::IsFinite(EffectiveWeight))
	{
		Result->SetNumberField(TEXT("effective_weight"), EffectiveWeight);
	}
	Result->SetNumberField(TEXT("effective_lod"), EffectiveLOD);
	Result->SetNumberField(TEXT("max_num_lods"), MaxNumLODs);
	Result->SetBoolField(TEXT("is_ready_for_deformation"), Errors.IsEmpty() && bTrained && bCompatible && bTransformsValid &&
		bDataProviderReady && bRegistered && bMeshRegistered && bActive && bTickEnabled && bWeightEnabled && bLODSupported &&
		(!bMorphInstance || bPostInitialized));
	Result->SetObjectField(TEXT("lighting"), Lighting);
	Result->SetArrayField(TEXT("errors"), Errors);
	Result->SetArrayField(TEXT("warnings"), Warnings);
	return ToJsonString(Result);
}

FString UMLDeformerScriptingSubsystem::Validate(UMLDeformerAsset* Asset)
{
	if (!ValidateAsset(Asset, TEXT("Asset")))
	{
		return FString();
	}
	FMLDeformerEditorModel* EditorModel = GetOrOpenEditorModel(Asset, nullptr);
	if (!EditorModel)
	{
		return FString();
	}
	UMLDeformerModel* Model = Asset->GetModel();
	if (!Model)
	{
		RaiseError(ErrorCode::Failed, TEXT("Asset"), TEXT("The asset has no model."));
		return FString();
	}
	EditorModel->UpdateEditorInputInfo();
	EditorModel->UpdateIsReadyForTrainingState();

	TArray<TSharedPtr<FJsonValue>> Errors;
	TArray<TSharedPtr<FJsonValue>> Warnings;
	AddErrorIfAny(Errors, TEXT("InputsMissing"), EditorModel->GetInputsErrorText());
	AddErrorIfAny(Warnings, TEXT("BaseAssetChanged"), EditorModel->GetBaseAssetChangedErrorText());
	AddErrorIfAny(Warnings, TEXT("VertexMapChanged"), EditorModel->GetVertexMapChangedErrorText());
	AddErrorIfAny(Errors, TEXT("SkeletalMeshNeedsReimport"), EditorModel->GetSkeletalMeshNeedsReimportErrorText());
	AddErrorIfAny(Warnings, TEXT("TargetAssetChanged"), EditorModel->GetTargetAssetChangedErrorText());
	if (!Model->GetSkeletalMesh())
	{
		Errors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("SkeletalMeshMissing"), TEXT("No skeletal mesh is set."))));
	}

	USkeletalMesh* SkeletalMesh = Model->GetSkeletalMesh();
	const UMLDeformerInputInfo* InputInfo = EditorModel->GetEditorInputInfo();
	TSet<FName> AvailableCurves;
	if (SkeletalMesh)
	{
		TArray<FName> CurveNames;
		UMLDeformerInputInfo::BuildCurveList(SkeletalMesh, CurveNames);
		AvailableCurves.Reserve(CurveNames.Num());
		AvailableCurves.Append(CurveNames);
		const FReferenceSkeleton& RefSkeleton = SkeletalMesh->GetRefSkeleton();
		const TArray<FBoneReference>& BoneList = Model->GetBoneIncludeList();
		for (int32 BoneIndex = 0; BoneIndex < BoneList.Num(); ++BoneIndex)
		{
			const FName BoneName = BoneList[BoneIndex].BoneName;
			if (BoneName.IsNone() || !BoneName.IsValid() || RefSkeleton.FindBoneIndex(BoneName) == INDEX_NONE)
			{
				Warnings.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("InputBoneMissing"),
					FString::Printf(TEXT("Input bone '%s' does not exist in skeletal mesh '%s' and is ignored."), *BoneName.ToString(), *SkeletalMesh->GetPathName()),
					FString::Printf(TEXT("BoneIncludeList[%d].boneName"), BoneIndex))));
			}
		}
		const TArray<FMLDeformerCurveReference>& CurveList = Model->GetCurveIncludeList();
		for (int32 CurveIndex = 0; CurveIndex < CurveList.Num(); ++CurveIndex)
		{
			const FName CurveName = CurveList[CurveIndex].CurveName;
			if (CurveName.IsNone() || !CurveName.IsValid() || !AvailableCurves.Contains(CurveName))
			{
				Warnings.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("InputCurveMissing"),
					FString::Printf(TEXT("Input curve '%s' does not exist in the skeleton or skeletal mesh curve metadata for '%s'."), *CurveName.ToString(), *SkeletalMesh->GetPathName()),
					FString::Printf(TEXT("CurveIncludeList[%d].curveName"), CurveIndex))));
			}
		}
	}

	TArray<TSharedPtr<FJsonValue>> Inputs;
	UMLDeformerGeomCacheModel* GeomCacheModel = Cast<UMLDeformerGeomCacheModel>(Model);
	if (GeomCacheModel)
	{
		const TArray<FMLDeformerGeomCacheTrainingInputAnim>& TrainingInputs = GeomCacheModel->GetTrainingInputAnims();
		for (int32 InputIndex = 0; InputIndex < TrainingInputs.Num(); ++InputIndex)
		{
			const FMLDeformerGeomCacheTrainingInputAnim& Input = TrainingInputs[InputIndex];
			const FString InputPath = FString::Printf(TEXT("TrainingInputAnims[%d]"), InputIndex);
			TSharedRef<FJsonObject> InputObject = MakeShared<FJsonObject>();
			InputObject->SetNumberField(TEXT("index"), InputIndex);
			InputObject->SetBoolField(TEXT("enabled"), Input.IsEnabled());
			const UAnimSequence* Anim = Input.GetAnimSequence();
			UGeometryCache* GeomCache = const_cast<UGeometryCache*>(Input.GetGeometryCache());
			InputObject->SetStringField(TEXT("anim_sequence"), Anim ? Anim->GetPathName() : FString());
			InputObject->SetStringField(TEXT("geometry_cache"), GeomCache ? GeomCache->GetPathName() : FString());
			TArray<TSharedPtr<FJsonValue>> InputErrors;
			if (!Anim)
			{
				InputErrors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("AnimSequenceMissing"), TEXT("No animation sequence is set."))));
			}
			if (!GeomCache)
			{
				InputErrors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("GeometryCacheMissing"), TEXT("No geometry cache is set."))));
			}
			if (Anim && Model->GetSkeletalMesh())
			{
				AddErrorIfAny(InputErrors, TEXT("IncompatibleSkeleton"), EditorModel->GetIncompatibleSkeletonErrorText(Model->GetSkeletalMesh(), Anim));
			}
			if (GeomCache && Model->GetSkeletalMesh())
			{
				AddErrorIfAny(InputErrors, TEXT("GeometryCacheMismatch"), GetGeomCacheErrorText(Model->GetSkeletalMesh(), GeomCache));
				AddErrorIfAny(InputErrors, TEXT("GeometryCacheMeshMapping"), GetGeomCacheMeshMappingErrorText(Model->GetSkeletalMesh(), GeomCache));
			}
			TArray<TSharedPtr<FJsonValue>> InputWarnings;
			if (GeomCache && Anim)
			{
				AddErrorIfAny(InputWarnings, TEXT("GeometryCacheAnimMismatch"), GetGeomCacheAnimSequenceErrorText(GeomCache, Anim), InputPath);
			}
			for (const TSharedPtr<FJsonValue>& InputError : InputErrors)
			{
				if (InputError && InputError->Type == EJson::Object)
				{
					const TSharedPtr<FJsonObject> ErrorObject = InputError->AsObject();
					if (ErrorObject)
					{
						ErrorObject->SetStringField(TEXT("property_path"), InputPath);
					}
				}
			}
			InputObject->SetArrayField(TEXT("errors"), InputErrors);
			InputObject->SetArrayField(TEXT("warnings"), InputWarnings);
			if (Input.IsEnabled())
			{
				for (const TSharedPtr<FJsonValue>& InputWarning : InputWarnings)
				{
					Warnings.Add(InputWarning);
				}
			}
			Inputs.Add(MakeShared<FJsonValueObject>(InputObject));
			if (Input.IsEnabled())
			{
				for (const TSharedPtr<FJsonValue>& InputError : InputErrors)
				{
					Errors.Add(InputError);
				}
			}
		}
	}

	const TSharedRef<FJsonObject> Settings = ExportObjectSettings(Model);
	const auto CheckGroups = [&Errors, &Settings, Model, SkeletalMesh, InputInfo, &AvailableCurves](
		const TCHAR* Field,
		const TCHAR* Members,
		bool bBoneGroups)
	{
		const TArray<TSharedPtr<FJsonValue>>* Groups = nullptr;
		if (!Model->IsSettingActive(FName(Field)) || !Settings->TryGetArrayField(Field, Groups) || !Groups)
		{
			return;
		}
		for (int32 GroupIndex = 0; GroupIndex < Groups->Num(); ++GroupIndex)
		{
			const FString GroupPath = FString::Printf(TEXT("%s[%d]"), Field, GroupIndex);
			const TSharedPtr<FJsonValue>& GroupValue = (*Groups)[GroupIndex];
			const TSharedPtr<FJsonObject>* Group = nullptr;
			if (!GroupValue || !GroupValue->TryGetObject(Group) || !Group || !*Group)
			{
				continue;
			}
			FString GroupName;
			(*Group)->TryGetStringField(TEXT("groupName"), GroupName);
			const TArray<TSharedPtr<FJsonValue>>* Names = nullptr;
			if (!(*Group)->TryGetArrayField(Members, Names) || !Names)
			{
				Errors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("GroupEmpty"), TEXT("The group has no members."), GroupPath)));
				continue;
			}
			if (Names->Num() <= 1)
			{
				Errors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(Names->IsEmpty() ? TEXT("GroupEmpty") : TEXT("GroupTooSmall"),
					FString::Printf(TEXT("Group '%s' requires at least two members."), *GroupName), GroupPath)));
			}
			for (int32 MemberIndex = 0; MemberIndex < Names->Num(); ++MemberIndex)
			{
				const TSharedPtr<FJsonValue>& NameValue = (*Names)[MemberIndex];
				const TSharedPtr<FJsonObject>* NameObject = nullptr;
				if (!NameValue || !NameValue->TryGetObject(NameObject) || !NameObject || !*NameObject)
				{
					continue;
				}
				FString Name;
				(*NameObject)->TryGetStringField(bBoneGroups ? TEXT("boneName") : TEXT("curveName"), Name);
				const FName MemberName(*Name);
				const FString MemberPath = FString::Printf(TEXT("%s.%s[%d]"), *GroupPath, Members, MemberIndex);
				if (MemberName.IsNone() || !MemberName.IsValid())
				{
					Errors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("GroupMemberInvalid"),
						FString::Printf(TEXT("Group '%s' contains an invalid or None member."), *GroupName), MemberPath)));
					continue;
				}
				const bool bExists = SkeletalMesh && (bBoneGroups
					? SkeletalMesh->GetRefSkeleton().FindBoneIndex(MemberName) != INDEX_NONE
					: AvailableCurves.Contains(MemberName));
				if (!bExists)
				{
					Errors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(bBoneGroups ? TEXT("GroupBoneMissing") : TEXT("GroupCurveMissing"),
						FString::Printf(TEXT("Group '%s' member '%s' does not exist on the skeletal mesh or its skeleton."), *GroupName, *Name), MemberPath)));
				}
				const bool bIncluded = InputInfo && (bBoneGroups
					? InputInfo->GetBoneNames().Contains(MemberName)
					: InputInfo->GetCurveNames().Contains(MemberName));
				if (!bIncluded)
				{
					Errors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("GroupMemberMissing"),
						FString::Printf(TEXT("Group '%s' member '%s' is not a valid model input."), *GroupName, *Name), MemberPath)));
				}
			}
		}
	};
	CheckGroups(TEXT("BoneGroups"), TEXT("boneNames"), true);
	CheckGroups(TEXT("CurveGroups"), TEXT("curveNames"), false);
	for (const TCHAR* Field : {TEXT("BoneMaskInfoMap"), TEXT("BoneGroupMaskInfoMap")})
	{
		const TSharedPtr<FJsonObject>* Masks = nullptr;
		if (!Model->IsSettingActive(FName(Field)) || !Settings->TryGetObjectField(Field, Masks) || !Masks || !*Masks)
		{
			continue;
		}
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : (*Masks)->Values)
		{
			const TSharedPtr<FJsonObject>* Mask = nullptr;
			if (!Pair.Value || !Pair.Value->TryGetObject(Mask) || !Mask || !*Mask)
			{
				continue;
			}
			FString Mode;
			FString Attribute;
			(*Mask)->TryGetStringField(TEXT("maskMode"), Mode);
			(*Mask)->TryGetStringField(TEXT("vertexAttributeName"), Attribute);
			if (Mode == TEXT("VertexAttribute") && !EditorModel->FindVertexAttributes(FName(*Attribute)).IsValid())
			{
				Errors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("VertexAttributeMissing"), FString::Printf(TEXT("%s: %s"), *Pair.Key, *Attribute))));
			}
		}
	}
	FString MaskChannel;
	FString GlobalAttribute;
	Settings->TryGetStringField(TEXT("MaskChannel"), MaskChannel);
	Settings->TryGetStringField(TEXT("VertexAttributeName"), GlobalAttribute);
	if (MaskChannel == TEXT("VertexAttribute") && !EditorModel->FindVertexAttributes(FName(*GlobalAttribute)).IsValid())
	{
		Errors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("VertexAttributeMissing"), GlobalAttribute)));
	}
	for (const TCHAR* Field : {TEXT("DetailPosesAnimSequence"), TEXT("DetailPosesGeomCache")})
	{
		FString Reference;
		if (Settings->TryGetStringField(Field, Reference) && (Reference.IsEmpty() || Reference == TEXT("None")))
		{
			Errors.Add(MakeShared<FJsonValueObject>(MakeErrorObject(FString(Field) + TEXT("Missing"), TEXT("A Detail Pose input reference is required."))));
		}
	}


	const FSoftObjectProperty* DetailAnimProperty = FindFProperty<FSoftObjectProperty>(Model->GetClass(), TEXT("DetailPosesAnimSequence"));
	const FSoftObjectProperty* DetailCacheProperty = FindFProperty<FSoftObjectProperty>(Model->GetClass(), TEXT("DetailPosesGeomCache"));
	if (DetailAnimProperty && DetailCacheProperty)
	{
		UAnimSequence* DetailAnim = Cast<UAnimSequence>(DetailAnimProperty->GetPropertyValue_InContainer(Model).LoadSynchronous());
		UGeometryCache* DetailCache = Cast<UGeometryCache>(DetailCacheProperty->GetPropertyValue_InContainer(Model).LoadSynchronous());
		if (SkeletalMesh && DetailAnim)
		{
			AddErrorIfAny(Errors, TEXT("DetailPoseIncompatibleSkeleton"),
				EditorModel->GetIncompatibleSkeletonErrorText(SkeletalMesh, DetailAnim), TEXT("DetailPosesAnimSequence"));
		}
		if (SkeletalMesh && DetailCache)
		{
			AddErrorIfAny(Errors, TEXT("DetailPoseGeometryCacheMismatch"),
				GetGeomCacheErrorText(SkeletalMesh, DetailCache), TEXT("DetailPosesGeomCache"));
			AddErrorIfAny(Errors, TEXT("DetailPoseGeometryCacheMeshMapping"),
				GetGeomCacheMeshMappingErrorText(SkeletalMesh, DetailCache), TEXT("DetailPosesGeomCache"));
		}
		if (DetailCache && DetailAnim)
		{
			AddErrorIfAny(Warnings, TEXT("DetailPoseGeometryCacheAnimMismatch"),
				GetGeomCacheAnimSequenceErrorText(DetailCache, DetailAnim), TEXT("DetailPosesGeomCache"));
		}
	}

	TArray<TSharedPtr<FJsonValue>> VizWarnings;
	UMLDeformerVizSettings* VizSettings = Model->GetVizSettings();
	if (VizSettings)
	{
		UAnimSequence* TestAnim = VizSettings->GetTestAnimSequence();
		if (SkeletalMesh && TestAnim)
		{
			AddErrorIfAny(VizWarnings, TEXT("VizIncompatibleSkeleton"),
				EditorModel->GetIncompatibleSkeletonErrorText(SkeletalMesh, TestAnim), TEXT("viz_settings.TestAnimSequence"));
		}
		if (!VizSettings->GetDeformerGraph() && !Model->GetDefaultDeformerGraphAssetPath().IsEmpty())
		{
			VizWarnings.Add(MakeShared<FJsonValueObject>(MakeErrorObject(TEXT("VizDeformerGraphMissing"),
				TEXT("This model requires a deformer graph. Without it linear skinning is used."), TEXT("viz_settings.DeformerGraph"))));
		}
		const UMLDeformerGeomCacheVizSettings* GeomCacheVizSettings = Cast<UMLDeformerGeomCacheVizSettings>(VizSettings);
		if (GeomCacheVizSettings)
		{
			UGeometryCache* TestCache = GeomCacheVizSettings->GetTestGroundTruth();
			if (TestCache && TestAnim)
			{
				AddErrorIfAny(VizWarnings, TEXT("VizGeometryCacheAnimMismatch"),
					GetGeomCacheAnimSequenceErrorText(TestCache, TestAnim), TEXT("viz_settings.GroundTruth"));
			}
			if (SkeletalMesh && TestCache)
			{
				AddErrorIfAny(VizWarnings, TEXT("VizGeometryCacheMismatch"),
					GetGeomCacheErrorText(SkeletalMesh, TestCache), TEXT("viz_settings.GroundTruth"));
				AddErrorIfAny(VizWarnings, TEXT("VizGeometryCacheMeshMapping"),
					GetGeomCacheMeshMappingErrorText(SkeletalMesh, TestCache), TEXT("viz_settings.GroundTruth"));
			}
		}
	}
	Warnings.Append(VizWarnings);
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("asset"), Asset->GetPathName());
	Result->SetStringField(TEXT("model_class"), Model->GetClass()->GetName());
	Result->SetBoolField(TEXT("is_ready_for_training"), EditorModel->IsReadyForTraining() && Errors.IsEmpty());
	Result->SetBoolField(TEXT("is_trained"), EditorModel->IsTrained());
	Result->SetNumberField(TEXT("num_training_frames"), EditorModel->GetNumTrainingFrames());
	Result->SetNumberField(TEXT("num_input_bones"), InputInfo ? InputInfo->GetNumBones() : 0);
	Result->SetNumberField(TEXT("num_input_curves"), InputInfo ? InputInfo->GetNumCurves() : 0);
	Result->SetNumberField(TEXT("num_bone_include_list"), Model->GetBoneIncludeList().Num());
	Result->SetArrayField(TEXT("inactive_model_settings"), GetInactiveModelSettings(Model, *Settings));
	Result->SetObjectField(TEXT("training_input_info"), BuildTrainingInputReport(Model, InputInfo));
	Result->SetArrayField(TEXT("errors"), Errors);
	Result->SetArrayField(TEXT("warnings"), Warnings);
	Result->SetArrayField(TEXT("training_inputs"), Inputs);
	Result->SetArrayField(TEXT("viz_warnings"), VizWarnings);
	if (!EditorModel->IsReadyForTraining() && Errors.IsEmpty())
	{
		Result->SetStringField(TEXT("not_ready_reason"), TEXT("The editor reports the model as not ready although no error text applies; check that the bone include list is not empty and that the geometry caches match the mesh."));
	}
	return ToJsonString(Result);
}

FString UMLDeformerScriptingSubsystem::RunTrainingNow(UMLDeformerAsset* Asset, bool bSaveAfterTraining, TSharedPtr<FMLDeformerTrainingControl> Control)
{
	FMLDeformerEditorToolkit* Toolkit = nullptr;
	FMLDeformerEditorModel* EditorModel = GetOrOpenEditorModel(Asset, &Toolkit);
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	if (!Asset)
	{
		Result->SetBoolField(TEXT("success"), false);
		Result->SetBoolField(TEXT("training_started"), false);
		Result->SetStringField(TEXT("error"), TEXT("An asset is required."));
		return ToJsonString(Result);
	}
	Result->SetStringField(TEXT("asset"), Asset->GetPathName());
	if (!EditorModel || !Toolkit)
	{
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), TEXT("Could not open the asset editor."));
		return ToJsonString(Result);
	}
	TSharedPtr<FJsonObject> Diagnostics;
	bool bReadyForTraining = false;
	if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Validate(Asset)), Diagnostics) && Diagnostics)
	{
		Diagnostics->TryGetBoolField(TEXT("is_ready_for_training"), bReadyForTraining);
	}
	if (!bReadyForTraining)
	{
		Result->SetBoolField(TEXT("success"), false);
		Result->SetBoolField(TEXT("training_started"), false);
		Result->SetStringField(TEXT("error"), TEXT("The model is not ready for training."));
		if (Diagnostics)
		{
			Result->SetObjectField(TEXT("validation"), Diagnostics);
		}
		return ToJsonString(Result);
	}
	UMLDeformerModel* Model = Asset->GetModel();
	const UMLDeformerMorphModel* MorphModel = Cast<UMLDeformerMorphModel>(Model);
	const int32 NumDeltasBefore = MorphModel ? MorphModel->GetMorphTargetDeltas().Num() : 0;
	const bool bWasTrained = EditorModel->IsTrained();
	const double StartTime = FPlatformTime::Seconds();
	EditorModel->SetTrainingControl(Control);
	ON_SCOPE_EXIT
	{
		EditorModel->SetTrainingControl(nullptr);
	};
	const bool bSuccess = Toolkit->Train(true);
	const double Duration = FPlatformTime::Seconds() - StartTime;
	const bool bIsTrained = EditorModel->IsTrained();
	bool bSaved = false;
	if (bSuccess && bSaveAfterTraining)
	{
		TArray<UPackage*> Packages = { Asset->GetOutermost() };
		bSaved = UEditorLoadingAndSavingUtils::SavePackages(Packages, false);
	}
	Result->SetBoolField(TEXT("success"), bSuccess && bIsTrained);
	Result->SetBoolField(TEXT("training_started"), true);
	Result->SetBoolField(TEXT("toolkit_reported_success"), bSuccess);
	Result->SetBoolField(TEXT("was_trained_before"), bWasTrained);
	Result->SetBoolField(TEXT("is_trained"), bIsTrained);
	Result->SetNumberField(TEXT("duration_seconds"), Duration);
	Result->SetNumberField(TEXT("num_morph_delta_values_before"), NumDeltasBefore);
	Result->SetNumberField(TEXT("num_morph_delta_values_after"), MorphModel ? MorphModel->GetMorphTargetDeltas().Num() : 0);
	Result->SetBoolField(TEXT("saved"), bSaved);
	if (Control)
	{
		Result->SetNumberField(TEXT("trainer_result"), Control->TrainerResult);
		Result->SetNumberField(TEXT("completed_iterations"), Control->CompletedIterations);
		Result->SetNumberField(TEXT("total_iterations"), Control->TotalIterations);
		Result->SetBoolField(TEXT("output_committed"), Control->bOutputCommitted);
		Result->SetBoolField(TEXT("cancel_requested"), Control->bCancelRequested);
		Result->SetStringField(TEXT("prior_payload_disposition"), Control->bOutputCommitted ? TEXT("Replaced") : TEXT("Preserved"));
	}
	return ToJsonString(Result);
}

UMLDeformerTrainingDataProcessorSettings* UMLDeformerScriptingSubsystem::GetOrCreateTrainingDataSettings(UMLDeformerAsset* Asset)
{
	if (!ValidateAsset(Asset, TEXT("Asset")) || !Asset)
	{
		return nullptr;
	}
	UMLDeformerModel* Model = Asset->GetModel();
	if (!Model)
	{
		return nullptr;
	}
	FString Error;
	if (!CanAccessAsset(Asset, !Model->GetTrainingDataProcessorSettings(), Error))
	{
		RaiseError(TEXT("PermissionDenied"), TEXT("Asset"), Error);
		return nullptr;
	}
	if (!Model->GetTrainingDataProcessorSettings())
	{
		Model->Modify();
		Model->SetTrainingDataProcessorSettings(NewObject<UMLDeformerTrainingDataProcessorSettings>(Model, NAME_None, RF_Transactional));
	}
	return Model->GetTrainingDataProcessorSettings();
}

UAsyncFunctionResultString* UMLDeformerScriptingSubsystem::GenerateTrainingData(UMLDeformerAsset* Asset, bool bSaveOutput)
{
	using UE::AsyncFunctionResult::MakeErrorResult;
	if (!Asset)
	{
		return MakeErrorResult<UAsyncFunctionResultString>(TEXT("[InvalidArgument:Asset] Asset is null."));
	}
	UMLDeformerModel* Model = Asset->GetModel();
	if (!Model)
	{
		return MakeErrorResult<UAsyncFunctionResultString>(TEXT("[InvalidArgument:Asset] The asset has no model."));
	}
	const UMLDeformerTrainingDataProcessorSettings* Settings = Model->GetTrainingDataProcessorSettings();
	USkeletalMesh* Mesh = Model->GetSkeletalMesh();
	if (!Settings || !Mesh || !Mesh->GetSkeleton())
	{
		return MakeErrorResult<UAsyncFunctionResultString>(TEXT("[InvalidArgument:Asset] Processor settings and a skeletal mesh with a skeleton are required."));
	}
	FString Error;
	if (!CanAccessAsset(Asset, false, Error) || !CanAccessAsset(Mesh, false, Error) || !CanAccessAsset(Mesh->GetSkeleton(), false, Error))
	{
		return MakeErrorResult<UAsyncFunctionResultString>(TEXT("[PermissionDenied:Asset] ") + Error);
	}
	const TSharedRef<FTrainingDataGeneration, ESPMode::ThreadSafe> State = MakeShared<FTrainingDataGeneration, ESPMode::ThreadSafe>();
	State->Asset.Reset(Asset);
	State->Settings.Reset(DuplicateObject<UMLDeformerTrainingDataProcessorSettings>(Settings, GetTransientPackage()));
	State->Skeleton.Reset(Mesh->GetSkeleton());
	State->Result.Reset(NewObject<UAsyncFunctionResultString>());
	State->bSaveOutput = bSaveOutput;
	const TWeakObjectPtr<UMLDeformerScriptingSubsystem> WeakSubsystem(this);
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([State, WeakSubsystem](float)
	{
		UAsyncFunctionResultString* AsyncResult = State->Result.Get();
		UMLDeformerTrainingDataProcessorSettings* Snapshot = State->Settings.Get();
		USkeleton* Skeleton = State->Skeleton.Get();
		if (!AsyncResult)
		{
			return false;
		}
		if (State->Processing.IsValid() && !State->Processing.IsReady())
		{
			return true;
		}
		if (!Snapshot || !Skeleton || !WeakSubsystem.IsValid() || AsyncResult->IsCanceled())
		{
			AsyncResult->SetError(TEXT("[Canceled:Generation] Generation was canceled or its editor context is unavailable."));
			return false;
		}
		if (!State->Processing.IsValid())
		{
			const FString ValidationError = TrainingDataProcessor::FTrainingDataProcessor::ValidateSettings(*Snapshot, Skeleton);
			if (!ValidationError.IsEmpty())
			{
				AsyncResult->SetError(TEXT("[InvalidArgument:Settings] ") + ValidationError);
				return false;
			}
			UAnimSequence* Output = Snapshot->OutputAnimSequence.Get();
			FString AccessError;
			if (!Output || !CanAccessAsset(Output, true, AccessError))
			{
				AsyncResult->SetError(TEXT("[PermissionDenied:Output] ") + AccessError);
				return false;
			}
			for (const FMLDeformerTrainingDataProcessorAnim& Input : Snapshot->AnimList)
			{
				if (Input.bEnabled && !CanAccessAsset(Input.AnimSequence.Get(), false, AccessError))
				{
					AsyncResult->SetError(TEXT("[PermissionDenied:Input] ") + AccessError);
					return false;
				}
			}
			State->Output.Reset(Output);
			State->RefSkeleton = Skeleton->GetReferenceSkeleton();
			if (!State->Processor.Sample(*Snapshot, *Skeleton))
			{
				AsyncResult->SetError(TEXT("[Failed:Sampling] Could not sample the configured input animations."));
				return false;
			}
			State->Processing = Async(EAsyncExecution::ThreadPool, [State]()
			{
				const UMLDeformerTrainingDataProcessorSettings* WorkerSettings = State->Settings.Get();
				if (!WorkerSettings)
				{
					return false;
				}
				return State->Processor.ProcessSamples(*WorkerSettings, State->RefSkeleton);
			});
			return true;
		}
		UAnimSequence* Output = State->Output.Get();
		FString AccessError;
		if (!Output || Output->GetSkeleton() != Skeleton || !CanAccessAsset(Output, true, AccessError))
		{
			AsyncResult->SetError(TEXT("[Failed:Output] The output changed or is no longer writable."));
			return false;
		}
		if (!State->Processing.Get())
		{
			AsyncResult->SetError(TEXT("[Failed:Processing] The configured poses could not be processed."));
			return false;
		}
		const bool bCaptureOpened = AsyncResult->BeginCaptureStep();
		ON_SCOPE_EXIT
		{
			if (bCaptureOpened)
			{
				AsyncResult->EndCaptureStep();
			}
		};
		Output->Modify();
		if (!State->Processor.Write(*Snapshot, State->RefSkeleton))
		{
			AsyncResult->SetError(TEXT("[Failed:Output] Could not write the output animation."));
			return false;
		}
		bool bSaved = false;
		if (State->bSaveOutput)
		{
			TArray<UPackage*> Packages = {Output->GetOutermost()};
			bSaved = UEditorLoadingAndSavingUtils::SavePackages(Packages, false);
			if (!bSaved)
			{
				AsyncResult->SetError(TEXT("[Failed:Save] Generation succeeded, but the output package could not be saved."));
				return false;
			}
		}
		const IAnimationDataModel* DataModel = Output->GetDataModel();
		if (!DataModel)
		{
			AsyncResult->SetError(TEXT("[Failed:Output] The generated animation has no data model."));
			return false;
		}
		TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		Result->SetBoolField(TEXT("success"), true);
		Result->SetBoolField(TEXT("saved"), bSaved);
		Result->SetStringField(TEXT("output_animation"), Output->GetPathName());
		Result->SetNumberField(TEXT("num_frames"), DataModel->GetNumberOfFrames());
		Result->SetNumberField(TEXT("frame_rate"), Output->GetSamplingFrameRate().AsDecimal());
		Result->SetNumberField(TEXT("random_seed"), Snapshot->RandomSeed);
		Result->SetBoolField(TEXT("reduce_frames"), Snapshot->bReduceFrames);
		Result->SetBoolField(TEXT("remix_poses"), Snapshot->bRemixPoses);
		Result->SetNumberField(TEXT("duration_seconds"), FPlatformTime::Seconds() - State->StartTime);
		AsyncResult->SetValue(ToJsonString(Result));
		return false;
	}));
	return State->Result.Get();
}

FString UMLDeformerScriptingSubsystem::ReadMaskWeights(
	UMLDeformerAsset* Asset,
	FName InputType,
	FName InputName,
	int32 StartVertex,
	int32 MaxVertices)
{
	if (!ValidateAsset(Asset, TEXT("Asset")) || !Asset)
	{
		return FString();
	}
	if (StartVertex < 0 || MaxVertices < 1 || MaxVertices > 4096)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("VertexRange"), TEXT("StartVertex must be nonnegative and MaxVertices must be between 1 and 4096."));
		return FString();
	}
	UMLDeformerMorphModel* Model = Cast<UMLDeformerMorphModel>(Asset->GetModel());
	if (!Model)
	{
		RaiseError(ErrorCode::NotSupported, TEXT("Asset"), TEXT("Mask readback requires a morph model."));
		return FString();
	}
	FString AccessError;
	if (!CanAccessAsset(Asset, false, AccessError) || !CanAccessAsset(Model->GetSkeletalMesh(), false, AccessError))
	{
		RaiseError(TEXT("PermissionDenied"), TEXT("Asset"), AccessError);
		return FString();
	}
	FMLDeformerEditorModel* EditorModel = GetOrOpenEditorModel(Asset, nullptr);
	if (!EditorModel)
	{
		return FString();
	}
	FMLDeformerMorphModelEditorModel* MorphEditor = static_cast<FMLDeformerMorphModelEditorModel*>(EditorModel);
	TArray<float> GlobalWeights;
	TArray<int32> VertexMap;
	FString Error;
	if (!MorphEditor->GetCurrentGlobalMaskWeights(GlobalWeights, VertexMap, Error))
	{
		RaiseError(ErrorCode::Failed, TEXT("Mesh"), Error);
		return FString();
	}
	TArray<float> InputWeights;
	if (InputType == FName("global"))
	{
		InputWeights.Init(1.0f, Model->GetNumBaseMeshVerts());
	}
	else if (!MorphEditor->GetCurrentInputMaskWeights(InputType, InputName, InputWeights, Error))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Input"), Error);
		return FString();
	}
	if (StartVertex >= VertexMap.Num())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("StartVertex"), TEXT("StartVertex is outside the LOD0 render vertex range."));
		return FString();
	}
	const int32 NumVertices = FMath::Min(MaxVertices, VertexMap.Num() - StartVertex);
	TArray<TSharedPtr<FJsonValue>> InputValues;
	TArray<TSharedPtr<FJsonValue>> GlobalValues;
	TArray<TSharedPtr<FJsonValue>> EffectiveValues;
	TArray<TSharedPtr<FJsonValue>> ImportedIndices;
	InputValues.Reserve(NumVertices);
	GlobalValues.Reserve(NumVertices);
	EffectiveValues.Reserve(NumVertices);
	ImportedIndices.Reserve(NumVertices);
	for (int32 VertexIndex = StartVertex; VertexIndex < StartVertex + NumVertices; ++VertexIndex)
	{
		const int32 ImportedIndex = VertexMap[VertexIndex];
		if (!InputWeights.IsValidIndex(ImportedIndex) || !GlobalWeights.IsValidIndex(VertexIndex))
		{
			RaiseError(ErrorCode::Failed, TEXT("Mesh"), TEXT("The mask buffers do not match the LOD0 vertex mapping."));
			return FString();
		}
		const float InputWeight = InputWeights[ImportedIndex];
		const float GlobalWeight = GlobalWeights[VertexIndex];
		const float EffectiveWeight = InputWeight * GlobalWeight;
		if (!FMath::IsFinite(InputWeight) || !FMath::IsFinite(GlobalWeight) || !FMath::IsFinite(EffectiveWeight))
		{
			RaiseError(ErrorCode::Failed, TEXT("Mask"), TEXT("The mask contains nonfinite weights."));
			return FString();
		}
		InputValues.Add(MakeShared<FJsonValueNumber>(InputWeight));
		GlobalValues.Add(MakeShared<FJsonValueNumber>(GlobalWeight));
		EffectiveValues.Add(MakeShared<FJsonValueNumber>(EffectiveWeight));
		ImportedIndices.Add(MakeShared<FJsonValueNumber>(ImportedIndex));
	}
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("asset"), Asset->GetPathName());
	Result->SetStringField(TEXT("source"), TEXT("current_authoring"));
	Result->SetStringField(TEXT("vertex_domain"), TEXT("render"));
	Result->SetStringField(TEXT("input_type"), InputType.ToString());
	Result->SetStringField(TEXT("input_name"), InputName.ToString());
	Result->SetNumberField(TEXT("lod"), 0);
	Result->SetNumberField(TEXT("num_render_vertices"), VertexMap.Num());
	Result->SetNumberField(TEXT("num_imported_vertices"), Model->GetNumBaseMeshVerts());
	Result->SetNumberField(TEXT("start_vertex"), StartVertex);
	Result->SetNumberField(TEXT("num_vertices"), NumVertices);
	Result->SetNumberField(TEXT("next_vertex"), StartVertex + NumVertices < VertexMap.Num() ? StartVertex + NumVertices : INDEX_NONE);
	Result->SetArrayField(TEXT("imported_vertex_indices"), ImportedIndices);
	Result->SetArrayField(TEXT("input_weights"), InputValues);
	Result->SetArrayField(TEXT("global_weights"), GlobalValues);
	Result->SetArrayField(TEXT("effective_weights"), EffectiveValues);
	return ToJsonString(Result);
}

FString UMLDeformerScriptingSubsystem::Train(UMLDeformerAsset* Asset, bool bSaveAfterTraining)
{
	if (!ValidateAsset(Asset, TEXT("Asset")))
	{
		return FString();
	}
	return RunTrainingNow(Asset, bSaveAfterTraining);
}

FString UMLDeformerScriptingSubsystem::NewJobId()
{
	// Keep the job table bounded by dropping the oldest finished jobs.
	constexpr int32 MaxJobs = 64;
	while (Jobs.Num() >= MaxJobs)
	{
		FString OldestFinished;
		double OldestEnd = TNumericLimits<double>::Max();
		for (const TPair<FString, FJob>& Pair : Jobs)
		{
			if (Pair.Value.EndTime > 0.0 && Pair.Value.EndTime < OldestEnd)
			{
				OldestEnd = Pair.Value.EndTime;
				OldestFinished = Pair.Key;
			}
		}
		if (OldestFinished.IsEmpty())
		{
			break;
		}
		Jobs.Remove(OldestFinished);
	}
	return FString::Printf(TEXT("job_%d"), NextJobNumber++);
}

FString UMLDeformerScriptingSubsystem::StartTraining(UMLDeformerAsset* Asset, bool bSaveAfterTraining)
{
	if (!ValidateAsset(Asset, TEXT("Asset")))
	{
		return FString();
	}
	const FString JobId = NewJobId();
	FJob& Job = Jobs.Add(JobId);
	Job.Type = TEXT("training");
	Job.Status = TEXT("Queued");
	Job.Asset = Asset;
	Job.bSaveAfterTraining = bSaveAfterTraining;
	Job.StartTime = FPlatformTime::Seconds();
	Job.TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this, JobId](float)
	{
		FJob* FoundJob = Jobs.Find(JobId);
		if (!FoundJob)
		{
			return false;
		}
		UMLDeformerAsset* JobAsset = FoundJob->Asset.Get();
		FoundJob->Status = TEXT("Running");
		FoundJob->TickerHandle.Reset();
		if (!JobAsset || !JobAsset->GetModel())
		{
			FoundJob->Status = TEXT("Failed");
			FoundJob->ResultJson = ToJsonString(MakeErrorObject(TEXT("AssetGone"), TEXT("The asset was destroyed before training started.")));
			FoundJob->EndTime = FPlatformTime::Seconds();
			return false;
		}
		const FString ResultJson = RunTrainingNow(JobAsset, FoundJob->bSaveAfterTraining, FoundJob->TrainingControl);
		FoundJob = Jobs.Find(JobId);
		if (FoundJob)
		{
			FoundJob->ResultJson = ResultJson;
			FoundJob->Status = ResultJson.Contains(TEXT("\"success\":true")) ? TEXT("Succeeded") : TEXT("Failed");
			FoundJob->EndTime = FPlatformTime::Seconds();
			if (FoundJob->TrainingControl)
			{
				if (FoundJob->TrainingControl->TrainerResult == static_cast<int32>(ETrainingResult::Aborted) ||
					FoundJob->TrainingControl->TrainerResult == static_cast<int32>(ETrainingResult::AbortedCantUse))
				{
					FoundJob->Status = TEXT("Cancelled");
				}
				FoundJob->TrainingControl->Publish(FoundJob->Status);
			}
		}
		return false;
	}), 0.0f);
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("job_id"), JobId);
	Result->SetStringField(TEXT("status"), Job.Status);
	Result->SetStringField(TEXT("note"), TEXT("Training runs on the next editor tick and blocks the game thread until it finishes; poll GetJobStatus."));
	return ToJsonString(Result);
}

FString UMLDeformerScriptingSubsystem::StartTrainingWithOptions(UMLDeformerAsset* Asset, const FString& JsonOptions)
{
	TSharedPtr<FJsonObject> Options;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(JsonOptions), Options) || !Options)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("JsonOptions"), TEXT("Expected a JSON object."));
		return FString();
	}
	for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : Options->Values)
	{
		const EJson ExpectedType = MakeStringView(Pair.Key) == TEXT("cancellation_policy") ? EJson::String :
			(MakeStringView(Pair.Key) == TEXT("save_after_training") ? EJson::Boolean :
			(MakeStringView(Pair.Key) == TEXT("cancel_after_iterations") ? EJson::Number : EJson::None));
		if (!Pair.Value || ExpectedType == EJson::None || Pair.Value->Type != ExpectedType)
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("JsonOptions"), FString::Printf(TEXT("Unknown option or incorrect type: %s"), *Pair.Key));
			return FString();
		}
	}
	FString Policy = TEXT("Discard");
	Options->TryGetStringField(TEXT("cancellation_policy"), Policy);
	if (Policy != TEXT("Discard") && Policy != TEXT("KeepUsable"))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("cancellation_policy"), TEXT("Use Discard or KeepUsable."));
		return FString();
	}
	bool bSave = false;
	Options->TryGetBoolField(TEXT("save_after_training"), bSave);
	TSharedPtr<FMLDeformerTrainingControl> Control = MakeShared<FMLDeformerTrainingControl>();
	Control->Policy = Policy == TEXT("KeepUsable") ? EMLDeformerTrainingCancellationPolicy::KeepUsable : EMLDeformerTrainingCancellationPolicy::Discard;
	double CancelAfter = INDEX_NONE;
	Options->TryGetNumberField(TEXT("cancel_after_iterations"), CancelAfter);
	if (!FMath::IsFinite(CancelAfter) || CancelAfter < -1.0 || CancelAfter > MAX_int32 || CancelAfter != FMath::FloorToDouble(CancelAfter))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("cancel_after_iterations"), TEXT("Use a nonnegative integer or -1."));
		return FString();
	}
	Control->CancelAfterIterations = static_cast<int32>(CancelAfter);
	for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : Options->Values)
	{
		if (MakeStringView(Pair.Key) != TEXT("cancellation_policy") && MakeStringView(Pair.Key) != TEXT("save_after_training") && MakeStringView(Pair.Key) != TEXT("cancel_after_iterations"))
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("JsonOptions"), FString::Printf(TEXT("Unknown training option: %s"), *Pair.Key));
			return FString();
		}
	}
	const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("MLDeformer/Jobs") / FGuid::NewGuid().ToString(EGuidFormats::Digits));
	if (!IFileManager::Get().MakeDirectory(*Directory, true))
	{
		RaiseError(ErrorCode::Failed, TEXT("ProgressPath"), TEXT("Could not create the training control directory."));
		return FString();
	}
	Control->ProgressPath = Directory / TEXT("progress.json");
	Control->CancelPath = Directory / TEXT("cancel.request");
	TSharedPtr<FJsonObject> Started;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(StartTraining(Asset, bSave)), Started) || !Started)
	{
		return FString();
	}
	const FString JobId = Started->GetStringField(TEXT("job_id"));
	FJob* Job = Jobs.Find(JobId);
	if (!Job)
	{
		return FString();
	}
	Control->JobId = JobId;
	Job->TrainingControl = Control;
	if (!Control->Publish(TEXT("Queued")))
	{
		FTSTicker::RemoveTicker(Job->TickerHandle);
		Job->TickerHandle.Reset();
		Job->Status = TEXT("Failed");
		Job->EndTime = FPlatformTime::Seconds();
		RaiseError(ErrorCode::Failed, TEXT("ProgressPath"), TEXT("Could not publish initial training progress."));
		return FString();
	}
	Started->SetStringField(TEXT("progress_path"), Control->ProgressPath);
	Started->SetStringField(TEXT("cancel_path"), Control->CancelPath);
	Started->SetStringField(TEXT("cancellation_policy"), Policy);
	return ToJsonString(Started.ToSharedRef());
}

FString UMLDeformerScriptingSubsystem::CancelTraining(const FString& JobId)
{
	FJob* Job = Jobs.Find(JobId);
	if (!Job || !Job->TrainingControl)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("JobId"), TEXT("A controlled training job is required."));
		return FString();
	}
	if (Job->EndTime == 0.0)
	{
		Job->TrainingControl->bCancelRequested = true;
	}
	return GetJobStatus(JobId);
}

FString UMLDeformerScriptingSubsystem::GetJobStatus(const FString& JobId)
{
	const FJob* Job = Jobs.Find(JobId);
	if (!Job)
	{
		RaiseError(ErrorCode::NotFound, TEXT("JobId"), FString::Printf(TEXT("No job with id '%s'."), *JobId));
		return FString();
	}
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("job_id"), JobId);
	Result->SetStringField(TEXT("type"), Job->Type);
	if (Job->TrainingControl)
	{
		Result->SetStringField(TEXT("progress_path"), Job->TrainingControl->ProgressPath);
		Result->SetStringField(TEXT("cancel_path"), Job->TrainingControl->CancelPath);
		Result->SetNumberField(TEXT("completed_iterations"), Job->TrainingControl->CompletedIterations);
		Result->SetBoolField(TEXT("cancel_requested"), Job->TrainingControl->bCancelRequested);
	}
	Result->SetStringField(TEXT("status"), Job->Status);
	const double EndTime = Job->EndTime > 0.0 ? Job->EndTime : FPlatformTime::Seconds();
	Result->SetNumberField(TEXT("elapsed_seconds"), EndTime - Job->StartTime);
	if (!Job->ResultJson.IsEmpty())
	{
		TSharedPtr<FJsonObject> ResultObject;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Job->ResultJson);
		if (FJsonSerializer::Deserialize(Reader, ResultObject) && ResultObject.IsValid())
		{
			Result->SetObjectField(TEXT("result"), ResultObject);
		}
		else
		{
			Result->SetStringField(TEXT("result_text"), Job->ResultJson);
		}
	}
	return ToJsonString(Result);
}

FString UMLDeformerScriptingSubsystem::GetMemoryStats(UMLDeformerAsset* Asset)
{
	if (!ValidateAsset(Asset, TEXT("Asset")))
	{
		return FString();
	}
	UMLDeformerModel* Model = Asset->GetModel();
	if (!Model)
	{
		return FString();
	}
	Model->UpdateMemoryUsage();
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("asset"), Asset->GetPathName());
	Result->SetStringField(TEXT("unit"), TEXT("bytes"));
	Result->SetBoolField(TEXT("is_estimate"), true);
	Result->SetBoolField(TEXT("invalidated"), Model->IsMemUsageInvalidated());
	Result->SetNumberField(TEXT("main_memory_bytes"), static_cast<double>(Model->GetMainMemUsageInBytes()));
	Result->SetNumberField(TEXT("gpu_memory_bytes"), static_cast<double>(Model->GetGPUMemUsageInBytes()));
	Result->SetNumberField(TEXT("cooked_asset_size_bytes"), static_cast<double>(Model->GetCookedAssetSizeInBytes()));
	Result->SetNumberField(TEXT("uncooked_asset_size_bytes"), static_cast<double>(Model->GetEditorAssetSizeInBytes()));
	const UMLDeformerMorphModel* MorphModel = Cast<UMLDeformerMorphModel>(Model);
	if (MorphModel)
	{
		Result->SetNumberField(TEXT("compressed_morph_data_bytes"), static_cast<double>(MorphModel->GetCompressedMorphDataSizeInBytes()));
		Result->SetNumberField(TEXT("uncompressed_morph_data_bytes"), static_cast<double>(MorphModel->GetUncompressedMorphDataSizeInBytes()));
		Result->SetNumberField(TEXT("num_morph_targets"), MorphModel->GetNumMorphTargets(0));
		Result->SetNumberField(TEXT("morph_compression_level"), MorphModel->GetMorphCompressionLevel());
		Result->SetNumberField(TEXT("morph_delta_zero_threshold"), MorphModel->GetMorphDeltaZeroThreshold());
	}
	TSharedPtr<FJsonObject> GPUStats;
	const TSharedRef<TJsonReader<>> GPUReader = TJsonReaderFactory<>::Create(GetGPUMemoryStats(Asset));
	if (FJsonSerializer::Deserialize(GPUReader, GPUStats) && GPUStats)
	{
		Result->SetObjectField(TEXT("gpu_buffers"), GPUStats);
	}
	Result->SetStringField(TEXT("source"), TEXT("UMLDeformerModel::UpdateMemoryUsage, the same provider as the asset editor statistics panel"));
	return ToJsonString(Result);
}

FString UMLDeformerScriptingSubsystem::GetRuntimeStats(UMLDeformerAsset* Asset)
{
	if (!ValidateAsset(Asset, TEXT("Asset")))
	{
		return FString();
	}
	FMLDeformerEditorModel* EditorModel = GetOrOpenEditorModel(Asset, nullptr);
	if (!EditorModel)
	{
		return FString();
	}
	const UMLDeformerComponent* Component = EditorModel->FindMLDeformerComponent(ActorID_Test_MLDeformed);
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("asset"), Asset->GetPathName());
	if (!Component)
	{
		Result->SetBoolField(TEXT("available"), false);
		Result->SetStringField(TEXT("reason"), TEXT("The asset editor has no test ML Deformer component."));
		return ToJsonString(Result);
	}
	const FMLDeformerPerfCounter& Counter = Component->GetTickPerfCounter();
	Result->SetBoolField(TEXT("available"), Counter.GetNumSamples() > 0);
	Result->SetStringField(TEXT("unit"), TEXT("microseconds"));
	Result->SetStringField(TEXT("scope"), TEXT("UMLDeformerComponent tick of the asset editor's test ML Deformed actor, includes model inference and component work"));
	Result->SetNumberField(TEXT("num_samples"), Counter.GetNumSamples());
	Result->SetNumberField(TEXT("history_size"), Counter.GetHistorySize());
	Result->SetNumberField(TEXT("last_us"), CyclesToMicroseconds(Counter.GetCycles()));
	Result->SetNumberField(TEXT("average_us"), CyclesToMicroseconds(Counter.GetCyclesAverage()));
	Result->SetNumberField(TEXT("min_us"), CyclesToMicroseconds(Counter.GetCyclesMin()));
	Result->SetNumberField(TEXT("max_us"), CyclesToMicroseconds(Counter.GetCyclesMax()));
	Result->SetStringField(TEXT("window"), TEXT("average over the ring history; min and max reset at history block boundaries"));
	return ToJsonString(Result);
}

FString UMLDeformerScriptingSubsystem::GetMorphActivityStats(UMLDeformerAsset* Asset)
{
	if (!ValidateAsset(Asset, TEXT("Asset")) || !Asset)
	{
		return FString();
	}
	if (!Cast<UMLDeformerMorphModel>(Asset->GetModel()))
	{
		RaiseError(ErrorCode::NotSupported, TEXT("Asset"), TEXT("Activity readback requires a morph model."));
		return FString();
	}
	FString AccessError;
	if (!CanAccessAsset(Asset, false, AccessError))
	{
		RaiseError(TEXT("PermissionDenied"), TEXT("Asset"), AccessError);
		return FString();
	}
	FMLDeformerEditorModel* EditorModel = GetOrOpenEditorModel(Asset, nullptr);
	if (!EditorModel)
	{
		return FString();
	}
	FMorphActivityStats Stats;
	const FMLDeformerMorphModelEditorModel* MorphEditor = static_cast<FMLDeformerMorphModelEditorModel*>(EditorModel);
	if (!MorphEditor->GetMorphActivityStats(Stats))
	{
		RaiseError(*Stats.ErrorCode, TEXT("Preview"), Stats.Error);
		return FString();
	}
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("asset"), Asset->GetPathName());
	Result->SetStringField(TEXT("source"), TEXT("tracked_preview_instance"));
	Result->SetNumberField(TEXT("active_count"), Stats.ActiveCount);
	Result->SetNumberField(TEXT("total_count"), Stats.TotalCount);
	Result->SetNumberField(TEXT("percentage"), Stats.Percentage);
	Result->SetNumberField(TEXT("effective_lod"), Stats.EffectiveLOD);
	Result->SetNumberField(TEXT("activity_threshold"), Stats.ActivityThreshold);
	Result->SetStringField(TEXT("activity_rule"), TEXT("abs(weight) >= activity_threshold"));
	Result->SetStringField(TEXT("component"), Stats.ComponentPath);
	Result->SetStringField(TEXT("animation"), Stats.AnimationPath);
	Result->SetNumberField(TEXT("animation_time_seconds"), Stats.AnimationTime);
	Result->SetBoolField(TEXT("is_playing"), Stats.bIsPlaying);
	Result->SetStringField(TEXT("sampling"), TEXT("Current game-thread weight snapshot, without advancing playback"));
	return ToJsonString(Result);
}

FString UMLDeformerScriptingSubsystem::ReadMorphTargetDeltas(
	UMLDeformerAsset* Asset,
	int32 MorphTargetIndex,
	int32 LOD,
	int32 StartVertex,
	int32 MaxVertices)
{
	if (!ValidateAsset(Asset, TEXT("Asset")) || !Asset)
	{
		return FString();
	}
	if (LOD != 0)
	{
		RaiseError(TEXT("UnsupportedLOD"), TEXT("LOD"), TEXT("Stored delta readback supports only LOD0. Transferred or compressed LODs are not reconstructed."));
		return FString();
	}
	if (MorphTargetIndex < 0 || StartVertex < 0 || MaxVertices < 1 || MaxVertices > 4096)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("VertexRange"), TEXT("Target and start indices must be nonnegative and MaxVertices must be between 1 and 4096."));
		return FString();
	}
	const UMLDeformerMorphModel* Model = Cast<UMLDeformerMorphModel>(Asset->GetModel());
	if (!Model)
	{
		RaiseError(ErrorCode::NotSupported, TEXT("Asset"), TEXT("Delta readback requires a morph model."));
		return FString();
	}
	FString AccessError;
	if (!CanAccessAsset(Asset, false, AccessError) || !CanAccessAsset(Model->GetSkeletalMesh(), false, AccessError))
	{
		RaiseError(TEXT("PermissionDenied"), TEXT("Asset"), AccessError);
		return FString();
	}
	const int32 NumImportedVertices = Model->GetNumBaseMeshVerts();
	const int32 NumDeltas = Model->GetMorphTargetDeltas().Num();
	if (NumImportedVertices <= 0 || NumDeltas == 0 || NumDeltas % NumImportedVertices != 0)
	{
		RaiseError(TEXT("MorphDataUnavailable"), TEXT("Asset"), TEXT("Stored LOD0 deltas are absent or inconsistent with the imported vertex count."));
		return FString();
	}
	if (MorphTargetIndex >= NumDeltas / NumImportedVertices)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("MorphTargetIndex"), TEXT("MorphTargetIndex is outside the stored target range."));
		return FString();
	}
	FMLDeformerEditorToolkit* Toolkit = nullptr;
	FMLDeformerEditorModel* EditorModel = GetOrOpenEditorModel(Asset, &Toolkit);
	if (!EditorModel || !Toolkit)
	{
		return FString();
	}
	if (Toolkit->IsTraining())
	{
		RaiseError(TEXT("Busy"), TEXT("Asset"), TEXT("Training is in progress."));
		return FString();
	}
	FMorphTargetDeltaPage Page;
	FString Error;
	const FMLDeformerMorphModelEditorModel* MorphEditor = static_cast<FMLDeformerMorphModelEditorModel*>(EditorModel);
	if (!MorphEditor->GetMorphTargetDeltaPage(MorphTargetIndex, StartVertex, MaxVertices, Page, Error))
	{
		RaiseError(TEXT("InconsistentMorphData"), TEXT("Target"), Error);
		return FString();
	}
	TArray<TSharedPtr<FJsonValue>> RenderIndices;
	TArray<TSharedPtr<FJsonValue>> ImportedIndices;
	TArray<TSharedPtr<FJsonValue>> ValidVertices;
	TArray<TSharedPtr<FJsonValue>> PositionDeltas;
	TArray<TSharedPtr<FJsonValue>> DebugDeltas;
	TArray<TSharedPtr<FJsonValue>> MaskWeights;
	TArray<TSharedPtr<FJsonValue>> DebugIncluded;
	const int32 NumVertices = Page.Vertices.Num();
	RenderIndices.Reserve(NumVertices);
	ImportedIndices.Reserve(NumVertices);
	ValidVertices.Reserve(NumVertices);
	PositionDeltas.Reserve(NumVertices);
	DebugDeltas.Reserve(NumVertices);
	MaskWeights.Reserve(NumVertices);
	DebugIncluded.Reserve(NumVertices);
	const auto MakeDeltaValue = [](const FVector3f& Delta)
	{
		TArray<TSharedPtr<FJsonValue>> Components;
		Components.Reserve(3);
		Components.Add(MakeShared<FJsonValueNumber>(Delta.X));
		Components.Add(MakeShared<FJsonValueNumber>(Delta.Y));
		Components.Add(MakeShared<FJsonValueNumber>(Delta.Z));
		return MakeShared<FJsonValueArray>(MoveTemp(Components));
	};
	for (int32 PageIndex = 0; PageIndex < NumVertices; ++PageIndex)
	{
		const FMorphTargetDeltaSample& Sample = Page.Vertices[PageIndex];
		RenderIndices.Add(MakeShared<FJsonValueNumber>(StartVertex + PageIndex));
		ImportedIndices.Add(MakeShared<FJsonValueNumber>(Sample.ImportedVertexIndex));
		ValidVertices.Add(MakeShared<FJsonValueBoolean>(Sample.ImportedVertexIndex != INDEX_NONE));
		PositionDeltas.Add(MakeDeltaValue(Sample.PositionDelta));
		DebugDeltas.Add(MakeDeltaValue(Sample.DebugPositionDelta));
		MaskWeights.Add(MakeShared<FJsonValueNumber>(Sample.InputMaskWeight));
		DebugIncluded.Add(MakeShared<FJsonValueBoolean>(Sample.bDebugIncluded));
	}
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("asset"), Asset->GetPathName());
	Result->SetStringField(TEXT("source"), TEXT("stored_uncompressed"));
	Result->SetStringField(TEXT("vertex_domain"), TEXT("render"));
	Result->SetStringField(TEXT("coordinate_space"), TEXT("skeletal_mesh_local_reference"));
	Result->SetStringField(TEXT("unit"), TEXT("centimeters"));
	Result->SetStringField(TEXT("compression_semantics"), TEXT("No compressed reconstruction. Generated render targets additionally apply global masks, filtering, LOD transfer and quantization."));
	Result->SetStringField(TEXT("debug_semantics"), TEXT("Stored deltas with the Editor debug input mask and global weight 1, before skinning, without runtime morph weights."));
	Result->SetNumberField(TEXT("lod"), 0);
	Result->SetNumberField(TEXT("morph_target_index"), MorphTargetIndex);
	Result->SetNumberField(TEXT("num_stored_targets"), Page.NumStoredTargets);
	Result->SetNumberField(TEXT("num_generated_targets"), Model->GetNumMorphTargets(0));
	Result->SetNumberField(TEXT("num_render_vertices"), Page.NumRenderVertices);
	Result->SetNumberField(TEXT("num_imported_vertices"), Page.NumImportedVertices);
	Result->SetNumberField(TEXT("start_vertex"), StartVertex);
	Result->SetNumberField(TEXT("num_vertices"), NumVertices);
	Result->SetNumberField(TEXT("next_vertex"), StartVertex + NumVertices < Page.NumRenderVertices ? StartVertex + NumVertices : INDEX_NONE);
	Result->SetNumberField(TEXT("delta_zero_threshold"), Page.DeltaZeroThreshold);
	Result->SetNumberField(TEXT("morph_compression_level"), Model->GetMorphCompressionLevel());
	Result->SetArrayField(TEXT("render_vertex_indices"), MoveTemp(RenderIndices));
	Result->SetArrayField(TEXT("imported_vertex_indices"), MoveTemp(ImportedIndices));
	Result->SetArrayField(TEXT("valid_vertices"), MoveTemp(ValidVertices));
	Result->SetArrayField(TEXT("position_deltas"), MoveTemp(PositionDeltas));
	Result->SetArrayField(TEXT("debug_position_deltas"), MoveTemp(DebugDeltas));
	Result->SetArrayField(TEXT("input_mask_weights"), MoveTemp(MaskWeights));
	Result->SetArrayField(TEXT("debug_included"), MoveTemp(DebugIncluded));
	return ToJsonString(Result);
}

FString UMLDeformerScriptingSubsystem::StartRuntimeProfile(UMLDeformerAsset* Asset, const FString& AnimSequencePath, int32 WarmupFrames, int32 SampleFrames)
{
	if (!ValidateAsset(Asset, TEXT("Asset")))
	{
		return FString();
	}
	if (SampleFrames <= 0 || static_cast<int64>(FMath::Max(0, WarmupFrames)) + SampleFrames > 1000000)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("SampleFrames"), TEXT("SampleFrames must be positive and total warmup plus sample steps cannot exceed 1000000."));
		return FString();
	}
	FMLDeformerEditorToolkit* Toolkit = nullptr;
	FMLDeformerEditorModel* EditorModel = GetOrOpenEditorModel(Asset, &Toolkit);
	if (!EditorModel || !Toolkit)
	{
		return FString();
	}
	SetTestAnimation(Toolkit, EditorModel, AnimSequencePath);
	for (FMLDeformerEditorActor* Actor : EditorModel->GetEditorActors())
	{
		if (Actor)
		{
			Actor->Pause(true);
		}
	}
	const FString JobId = NewJobId();
	FJob& Job = Jobs.Add(JobId);
	Job.Type = TEXT("runtime_profile");
	Job.Status = TEXT("Running");
	Job.Asset = Asset;
	Job.WarmupFrames = FMath::Max(0, WarmupFrames);
	Job.SampleFrames = SampleFrames;
	Job.StartTime = FPlatformTime::Seconds();
	Job.SamplesMicroseconds.Reserve(SampleFrames);
	Job.TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UMLDeformerScriptingSubsystem::TickRuntimeProfile, JobId), 0.0f);
	PushUnthrottledEditor();
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("job_id"), JobId);
	Result->SetStringField(TEXT("status"), Job.Status);
	Result->SetNumberField(TEXT("warmup_frames"), Job.WarmupFrames);
	Result->SetNumberField(TEXT("sample_frames"), SampleFrames);
	return ToJsonString(Result);
}

bool UMLDeformerScriptingSubsystem::TickRuntimeProfile(float DeltaTime, FString JobId)
{
	FJob* Job = Jobs.Find(JobId);
	if (!Job)
	{
		PopUnthrottledEditor();
		return false;
	}
	const auto FailJob = [this, Job](const TCHAR* Code, const TCHAR* Message)
	{
		PopUnthrottledEditor();
		Job->Status = TEXT("Failed");
		Job->ResultJson = ToJsonString(MakeErrorObject(Code, Message));
		Job->EndTime = FPlatformTime::Seconds();
		Job->TickerHandle.Reset();
		return false;
	};
	UMLDeformerAsset* Asset = Job->Asset.Get();
	if (!Asset || !GEditor)
	{
		return FailJob(TEXT("AssetGone"), TEXT("The asset or the editor disappeared during profiling."));
	}
	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	FMLDeformerEditorToolkit* Toolkit = AssetEditorSubsystem ? static_cast<FMLDeformerEditorToolkit*>(AssetEditorSubsystem->FindEditorForAsset(Asset, false)) : nullptr;
	FMLDeformerEditorModel* EditorModel = Toolkit ? Toolkit->GetActiveModel() : nullptr;
	if (!EditorModel)
	{
		return FailJob(TEXT("EditorClosed"), TEXT("The asset editor was closed during profiling."));
	}
	FMLDeformerEditorActor* TestActor = EditorModel->FindEditorActor(ActorID_Test_MLDeformed);
	UMLDeformerComponent* Component = TestActor ? TestActor->GetMLDeformerComponent() : nullptr;
	USkeletalMeshComponent* SkelMeshComponent = TestActor ? TestActor->GetSkeletalMeshComponent() : nullptr;
	if (!TestActor || !Component || !SkelMeshComponent)
	{
		return FailJob(TEXT("ComponentMissing"), TEXT("The asset editor has no test ML Deformer component to profile."));
	}
	UMLDeformerModel* Model = EditorModel->GetModel();
	if (!Model)
	{
		return FailJob(TEXT("ModelMissing"), TEXT("The asset lost its model during profiling."));
	}

	constexpr float Step = 1.0f / 60.0f;
	constexpr int32 SamplesPerTick = 16;
	const int32 EndFrame = FMath::Min(Job->FramesSeen + SamplesPerTick, Job->WarmupFrames + Job->SampleFrames);
	while (Job->FramesSeen < EndFrame)
	{
		TestActor->SetPlayPosition((Job->FramesSeen + 1) * Step, true);
		SkelMeshComponent->TickAnimation(0.0f, false);
		SkelMeshComponent->RefreshBoneTransforms(nullptr);
		UActorComponent* TickTarget = Component;
		TickTarget->TickComponent(Step, LEVELTICK_All, nullptr);
		++Job->FramesSeen;
		if (Job->FramesSeen > Job->WarmupFrames)
		{
			Job->SamplesMicroseconds.Add(CyclesToMicroseconds(Component->GetTickPerfCounter().GetCycles()));
		}
	}
	if (Job->SamplesMicroseconds.Num() < Job->SampleFrames)
	{
		return true;
	}

	TArray<float> Values;
	Values.Reserve(Job->SamplesMicroseconds.Num());
	double Sum = 0.0;
	double SumSquares = 0.0;
	double MaxValue = 0.0;
	for (double Sample : Job->SamplesMicroseconds)
	{
		Values.Add(static_cast<float>(Sample));
		Sum += Sample;
		SumSquares += Sample * Sample;
		MaxValue = FMath::Max(MaxValue, Sample);
	}
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("asset"), Asset->GetPathName());
	Result->SetStringField(TEXT("unit"), TEXT("microseconds"));
	Result->SetStringField(TEXT("scope"), TEXT("UMLDeformerComponent::TickComponent of the asset editor's test ML Deformed actor, sampled at fixed 1/60-second animation positions with playback paused, 16 samples per editor tick; includes model inference and component work, excludes GPU morph application and animation evaluation"));
	Result->SetNumberField(TEXT("animation_step_seconds"), Step);
	Result->SetNumberField(TEXT("samples_per_editor_tick"), SamplesPerTick);
	Result->SetNumberField(TEXT("warmup_frames"), Job->WarmupFrames);
	Result->SetNumberField(TEXT("sample_frames"), Job->SampleFrames);
	Result->SetObjectField(TEXT("tick_time_us"), MakeDistributionObject(Values, Sum, SumSquares, MaxValue));
	Result->SetNumberField(TEXT("min_us"), Values.Num() > 0 ? Values[0] : 0.0);
	Result->SetNumberField(TEXT("wall_seconds"), FPlatformTime::Seconds() - Job->StartTime);
	const UMLDeformerVizSettings* VizSettings = Model->GetVizSettings();
	const UAnimSequence* TestAnim = VizSettings ? VizSettings->GetTestAnimSequence() : nullptr;
	Result->SetStringField(TEXT("test_anim_sequence"), TestAnim ? TestAnim->GetPathName() : FString());
	Job->ResultJson = ToJsonString(Result);
	Job->Status = TEXT("Succeeded");
	Job->EndTime = FPlatformTime::Seconds();
	Job->TickerHandle.Reset();
	PopUnthrottledEditor();
	return false;
}

FString UMLDeformerScriptingSubsystem::RebuildMorphTargets(UMLDeformerAsset* Asset)
{
	if (!ValidateAsset(Asset, TEXT("Asset")))
	{
		return FString();
	}
	UMLDeformerMorphModel* MorphModel = Cast<UMLDeformerMorphModel>(Asset->GetModel());
	if (!MorphModel)
	{
		RaiseError(ErrorCode::NotSupported, TEXT("Asset"), TEXT("The model is not a morph target based model."));
		return FString();
	}
	FMLDeformerEditorModel* EditorModel = GetOrOpenEditorModel(Asset, nullptr);
	if (!EditorModel)
	{
		return FString();
	}
	FMLDeformerMorphModelEditorModel* MorphEditorModel = static_cast<FMLDeformerMorphModelEditorModel*>(EditorModel);
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("asset"), Asset->GetPathName());
	if (MorphModel->GetMorphTargetDeltas().IsEmpty() || MorphModel->GetNumBaseMeshVerts() <= 0)
	{
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), TEXT("The model has no stored morph target deltas to rebuild from; train it first."));
		return ToJsonString(Result);
	}
	const double StartTime = FPlatformTime::Seconds();
	Asset->Modify();
	MorphModel->Modify();
	MorphEditorModel->RebuildEngineMorphTargets();
	MorphModel->UpdateMemoryUsage();
	Asset->MarkPackageDirty();
	Result->SetBoolField(TEXT("success"), true);
	Result->SetNumberField(TEXT("duration_seconds"), FPlatformTime::Seconds() - StartTime);
	Result->SetNumberField(TEXT("num_morph_targets"), MorphModel->GetMorphTargetDeltas().Num() / MorphModel->GetNumBaseMeshVerts());
	Result->SetNumberField(TEXT("compressed_morph_data_bytes"), static_cast<double>(MorphModel->GetCompressedMorphDataSizeInBytes()));
	Result->SetNumberField(TEXT("uncompressed_morph_data_bytes"), static_cast<double>(MorphModel->GetUncompressedMorphDataSizeInBytes()));
	Result->SetNumberField(TEXT("gpu_memory_bytes"), static_cast<double>(MorphModel->GetGPUMemUsageInBytes()));
	Result->SetNumberField(TEXT("morph_compression_level"), MorphModel->GetMorphCompressionLevel());
	Result->SetNumberField(TEXT("morph_delta_zero_threshold"), MorphModel->GetMorphDeltaZeroThreshold());
	Result->SetNumberField(TEXT("max_morph_target_error_units"), MorphModel->GetMaxMorphTargetErrorInUnits());
	Result->SetNumberField(TEXT("num_morph_target_error_entries"), MorphModel->GetMorphTargetErrorOrder().Num());
	Result->SetBoolField(TEXT("retrained"), false);
	return ToJsonString(Result);
}

FString UMLDeformerScriptingSubsystem::EvaluateAgainstGroundTruth(UMLDeformerAsset* Asset, const FString& AnimSequencePath, const FString& GeometryCachePath, int32 StartFrame, int32 EndFrame, int32 MaxOutliers)
{
	if (!ValidateAsset(Asset, TEXT("Asset")))
	{
		return FString();
	}
	UMLDeformerGeomCacheModel* GeomCacheModel = Cast<UMLDeformerGeomCacheModel>(Asset->GetModel());
	UMLDeformerMorphModel* MorphModel = Cast<UMLDeformerMorphModel>(Asset->GetModel());
	if (!GeomCacheModel || !MorphModel)
	{
		RaiseError(ErrorCode::NotSupported, TEXT("Asset"), TEXT("Evaluation supports morph target based models with geometry cache training data."));
		return FString();
	}
	if (!MorphModel->IsTrained() || MorphModel->GetMorphTargetDeltas().IsEmpty())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Asset"), TEXT("The model is not trained."));
		return FString();
	}
	UAnimSequence* Anim = LoadObject<UAnimSequence>(nullptr, *AnimSequencePath);
	UGeometryCache* GeomCache = LoadObject<UGeometryCache>(nullptr, *GeometryCachePath);
	if (!Anim || !GeomCache)
	{
		RaiseError(ErrorCode::NotFound, TEXT("AnimSequencePath"), TEXT("The animation sequence or geometry cache could not be loaded."));
		return FString();
	}
	if (EndFrame < StartFrame || StartFrame < 0)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("StartFrame"), TEXT("The frame range is invalid."));
		return FString();
	}
	const int32 NumBaseVerts = MorphModel->GetNumBaseMeshVerts();
	const int32 NumFrames = EndFrame - StartFrame + 1;
	constexpr int64 MaxSamples = 50000000;
	if (NumBaseVerts <= 0 || static_cast<int64>(NumFrames) * NumBaseVerts > MaxSamples)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("EndFrame"), FString::Printf(TEXT("The range covers %lld vertex samples; evaluate at most %lld per call."), static_cast<int64>(NumFrames) * NumBaseVerts, MaxSamples));
		return FString();
	}
	FMLDeformerEditorToolkit* Toolkit = nullptr;
	FMLDeformerEditorModel* EditorModel = GetOrOpenEditorModel(Asset, &Toolkit);
	if (!EditorModel || !Toolkit)
	{
		return FString();
	}

	// Rebuilding first makes the stored deltas match the runtime weights, including Detail Pose residual morphs that are stripped on save.
	static_cast<FMLDeformerMorphModelEditorModel*>(EditorModel)->RebuildEngineMorphTargets();

	// The preview animation is switched first, because that resynchronizes the editor model and must not see the temporary input.
	UAnimSequence* PreviousTestAnim = SetTestAnimation(Toolkit, EditorModel, AnimSequencePath);
	FMLDeformerEditorActor* TestActor = EditorModel->FindEditorActor(ActorID_Test_MLDeformed);
	UMLDeformerComponent* MLComponent = TestActor ? TestActor->GetMLDeformerComponent() : nullptr;
	USkeletalMeshComponent* SkelMeshComponent = TestActor ? TestActor->GetSkeletalMeshComponent() : nullptr;
	UMLDeformerMorphModelInstance* ModelInstance = MLComponent ? Cast<UMLDeformerMorphModelInstance>(MLComponent->GetModelInstance()) : nullptr;

	// The sampler works on a training input, so the evaluation pair is added as a temporary input that is removed afterwards and never saved.
	TArray<FMLDeformerGeomCacheTrainingInputAnim>& Inputs = GeomCacheModel->GetTrainingInputAnims();
	const int32 TempIndex = Inputs.AddDefaulted();
	Inputs[TempIndex].SetAnimSequence(Anim);
	Inputs[TempIndex].SetGeometryCache(GeomCache);
	Inputs[TempIndex].SetEnabled(true);
	TSharedPtr<FMLDeformerSampler> Sampler = EditorModel->CreateSamplerObject();
	if (Sampler.IsValid())
	{
		Sampler->Init(EditorModel, TempIndex);
	}

	const TArray<FVector3f>& Deltas = MorphModel->GetMorphTargetDeltas();
	const int32 NumMorphTargets = Deltas.Num() / NumBaseVerts;
	const int32 OutlierLimit = FMath::Clamp(MaxOutliers, 0, 1000);
	TArray<float> ErrorLengths;
	TArray<float> LinearSkinErrorLengths;
	TArray<float> CorrectionLengths;
	ErrorLengths.Reserve(NumFrames * NumBaseVerts);
	LinearSkinErrorLengths.Reserve(NumFrames * NumBaseVerts);
	CorrectionLengths.Reserve(NumFrames * NumBaseVerts);
	TArray<FVector3f> Predicted;
	Predicted.SetNumZeroed(NumBaseVerts);
	TArray<FOutlierRecord> Outliers;
	Outliers.Reserve(OutlierLimit + 1);
	TArray<TSharedPtr<FJsonValue>> PerFrame;
	double ErrorSum = 0.0;
	double ErrorSumSquares = 0.0;
	double ErrorMax = 0.0;
	double LinearSum = 0.0;
	double LinearSumSquares = 0.0;
	double LinearMax = 0.0;
	double CorrectionSum = 0.0;
	double CorrectionSumSquares = 0.0;
	double CorrectionMax = 0.0;
	int32 NumNonFinite = 0;
	int32 FramesEvaluated = 0;
	int32 WorstFrame = INDEX_NONE;
	double WorstFrameMean = -1.0;
	FString EvaluationError;

	if (!Sampler.IsValid())
	{
		EvaluationError = TEXT("The editor model could not create a sampler.");
	}
	else if (!TestActor || !MLComponent || !SkelMeshComponent || !ModelInstance)
	{
		EvaluationError = TEXT("The asset editor's test actor has no morph model instance; the model cannot be evaluated at runtime.");
	}
	else if (NumMorphTargets <= 0)
	{
		EvaluationError = TEXT("The model has no morph targets.");
	}
	else
	{
		FScopedSlowTask SlowTask(static_cast<float>(NumFrames), NSLOCTEXT("MLDeformerScripting", "Evaluating", "Evaluating ML Deformer against ground truth"));
		SlowTask.MakeDialog(false);
		for (int32 Frame = StartFrame; Frame <= EndFrame; ++Frame)
		{
			SlowTask.EnterProgressFrame(1.0f);
			Sampler->Sample(Frame);
			const TArray<float>& GroundTruthDeltas = Sampler->GetVertexDeltas();
			if (GroundTruthDeltas.Num() != NumBaseVerts * 3)
			{
				EvaluationError = FString::Printf(TEXT("The sampler returned %d delta values for %d base vertices at frame %d."), GroundTruthDeltas.Num(), NumBaseVerts, Frame);
				break;
			}
			PoseTestActor(EditorModel, Frame);
			const FExternalMorphSetWeights* WeightData = ModelInstance->FindWeightData(SkelMeshComponent->GetPredictedLODLevel());
			if (!WeightData || WeightData->Weights.Num() < NumMorphTargets)
			{
				EvaluationError = FString::Printf(TEXT("The model instance exposes %d morph weights but the model stores %d morph targets."), WeightData ? WeightData->Weights.Num() : 0, NumMorphTargets);
				break;
			}
			FMemory::Memzero(Predicted.GetData(), Predicted.Num() * sizeof(FVector3f));
			for (int32 MorphIndex = 0; MorphIndex < NumMorphTargets; ++MorphIndex)
			{
				const float Weight = WeightData->Weights[MorphIndex];
				if (FMath::IsNearlyZero(Weight))
				{
					continue;
				}
				const FVector3f* MorphDeltas = Deltas.GetData() + MorphIndex * NumBaseVerts;
				for (int32 VertexIndex = 0; VertexIndex < NumBaseVerts; ++VertexIndex)
				{
					Predicted[VertexIndex] += MorphDeltas[VertexIndex] * Weight;
				}
			}
			double FrameErrorSum = 0.0;
			for (int32 VertexIndex = 0; VertexIndex < NumBaseVerts; ++VertexIndex)
			{
				const FVector3f GroundTruth(GroundTruthDeltas[VertexIndex * 3], GroundTruthDeltas[VertexIndex * 3 + 1], GroundTruthDeltas[VertexIndex * 3 + 2]);
				const FVector3f& Prediction = Predicted[VertexIndex];
				if (GroundTruth.ContainsNaN() || Prediction.ContainsNaN())
				{
					++NumNonFinite;
					continue;
				}
				const float Error = (Prediction - GroundTruth).Length();
				const float LinearError = GroundTruth.Length();
				const float Correction = Prediction.Length();
				ErrorLengths.Add(Error);
				LinearSkinErrorLengths.Add(LinearError);
				CorrectionLengths.Add(Correction);
				ErrorSum += Error;
				ErrorSumSquares += Error * Error;
				ErrorMax = FMath::Max(ErrorMax, static_cast<double>(Error));
				LinearSum += LinearError;
				LinearSumSquares += LinearError * LinearError;
				LinearMax = FMath::Max(LinearMax, static_cast<double>(LinearError));
				CorrectionSum += Correction;
				CorrectionSumSquares += Correction * Correction;
				CorrectionMax = FMath::Max(CorrectionMax, static_cast<double>(Correction));
				FrameErrorSum += Error;
				if (OutlierLimit > 0 && (Outliers.Num() < OutlierLimit || Error > Outliers.Last().Error))
				{
					FOutlierRecord Record;
					Record.Frame = Frame;
					Record.Vertex = VertexIndex;
					Record.Error = Error;
					Record.GroundTruthLength = LinearError;
					Record.PredictedLength = Correction;
					int32 InsertIndex = 0;
					while (InsertIndex < Outliers.Num() && Outliers[InsertIndex].Error >= Error)
					{
						++InsertIndex;
					}
					Outliers.Insert(Record, InsertIndex);
					if (Outliers.Num() > OutlierLimit)
					{
						Outliers.Pop();
					}
				}
			}
			const double FrameMean = FrameErrorSum / NumBaseVerts;
			if (FrameMean > WorstFrameMean)
			{
				WorstFrameMean = FrameMean;
				WorstFrame = Frame;
			}
			TSharedRef<FJsonObject> FrameObject = MakeShared<FJsonObject>();
			FrameObject->SetNumberField(TEXT("frame"), Frame);
			FrameObject->SetNumberField(TEXT("mean_error"), FrameMean);
			PerFrame.Add(MakeShared<FJsonValueObject>(FrameObject));
			++FramesEvaluated;
		}
	}

	// Restore the asset state the evaluation changed: drop the temporary input, resynchronize the editor model, restore the preview animation.
	Sampler.Reset();
	if (Inputs.IsValidIndex(TempIndex) && Inputs[TempIndex].GetAnimSequence() == Anim && Inputs[TempIndex].GetGeometryCache() == GeomCache)
	{
		Inputs.RemoveAt(TempIndex);
	}
	EditorModel->TriggerInputAssetChanged(true);
	if (PreviousTestAnim)
	{
		SetTestAnimation(Toolkit, EditorModel, PreviousTestAnim->GetPathName());
	}

	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("asset"), Asset->GetPathName());
	Result->SetStringField(TEXT("model_class"), MorphModel->GetClass()->GetName());
	Result->SetStringField(TEXT("anim_sequence"), Anim->GetPathName());
	Result->SetStringField(TEXT("ground_truth"), GeomCache->GetPathName());
	Result->SetNumberField(TEXT("start_frame"), StartFrame);
	Result->SetNumberField(TEXT("end_frame"), EndFrame);
	Result->SetNumberField(TEXT("frames_evaluated"), FramesEvaluated);
	Result->SetNumberField(TEXT("num_vertices"), NumBaseVerts);
	Result->SetNumberField(TEXT("num_morph_targets"), NumMorphTargets);
	Result->SetNumberField(TEXT("samples"), ErrorLengths.Num());
	Result->SetNumberField(TEXT("non_finite_samples"), NumNonFinite);
	const int64 PossibleSamples = static_cast<int64>(FramesEvaluated) * NumBaseVerts;
	Result->SetNumberField(TEXT("coverage"), PossibleSamples > 0 ? static_cast<double>(ErrorLengths.Num()) / static_cast<double>(PossibleSamples) : 0.0);
	Result->SetStringField(TEXT("unit"), TEXT("centimeters"));
	Result->SetStringField(TEXT("stage"), TEXT("CPU reconstruction of the runtime morph weights (from the editor's test ML Deformer component, including clamping and Detail Pose blending with sequential frame order) applied to the uncompressed stored morph deltas, compared with the sampler's ground truth deltas in the model's training delta space; GPU morph compression is not included"));
	Result->SetStringField(TEXT("linear_skinning_error_definition"), TEXT("Length of the inverse-skinned ground truth delta in training space."));
	Result->SetStringField(TEXT("coordinate_space"), TEXT("pre_skinning_training_deltas"));
	Result->SetStringField(TEXT("ml_error_definition"), TEXT("Length of reconstructed minus ground truth deltas before skinning and GPU compression."));
	Result->SetStringField(TEXT("metric_limitation"), TEXT("Inverse skinning can amplify errors near singular blended transforms. Use final GPU positions for component-space surface error."));
	Result->SetObjectField(TEXT("ml_error"), MakeDistributionObject(ErrorLengths, ErrorSum, ErrorSumSquares, ErrorMax));
	Result->SetObjectField(TEXT("linear_skinning_error"), MakeDistributionObject(LinearSkinErrorLengths, LinearSum, LinearSumSquares, LinearMax));
	Result->SetObjectField(TEXT("correction_magnitude"), MakeDistributionObject(CorrectionLengths, CorrectionSum, CorrectionSumSquares, CorrectionMax));
	if (ErrorLengths.Num() > 0 && LinearSum > 0.0)
	{
		Result->SetNumberField(TEXT("ml_to_linear_mean_error_ratio"), (ErrorSum / ErrorLengths.Num()) / (LinearSum / LinearSkinErrorLengths.Num()));
	}
	Result->SetNumberField(TEXT("worst_frame"), WorstFrame);
	Result->SetNumberField(TEXT("worst_frame_mean_error"), WorstFrameMean);
	TArray<TSharedPtr<FJsonValue>> OutlierArray;
	OutlierArray.Reserve(Outliers.Num());
	for (const FOutlierRecord& Record : Outliers)
	{
		TSharedRef<FJsonObject> OutlierObject = MakeShared<FJsonObject>();
		OutlierObject->SetNumberField(TEXT("frame"), Record.Frame);
		OutlierObject->SetNumberField(TEXT("vertex"), Record.Vertex);
		OutlierObject->SetNumberField(TEXT("error"), Record.Error);
		OutlierObject->SetNumberField(TEXT("ground_truth_length"), Record.GroundTruthLength);
		OutlierObject->SetNumberField(TEXT("predicted_length"), Record.PredictedLength);
		OutlierArray.Add(MakeShared<FJsonValueObject>(OutlierObject));
	}
	Result->SetArrayField(TEXT("outliers"), OutlierArray);
	Result->SetArrayField(TEXT("per_frame_mean_error"), PerFrame);
	Result->SetBoolField(TEXT("success"), EvaluationError.IsEmpty() && FramesEvaluated > 0);
	if (!EvaluationError.IsEmpty())
	{
		Result->SetStringField(TEXT("error"), EvaluationError);
	}
	return ToJsonString(Result);
}

FString UMLDeformerScriptingSubsystem::GetDeformerGraph(UMLDeformerAsset* Asset)
{
	if (!ValidateAsset(Asset, TEXT("Asset")))
	{
		return FString();
	}
	const UMLDeformerVizSettings* VizSettings = Asset->GetModel()->GetVizSettings();
	const UMeshDeformer* Graph = VizSettings ? VizSettings->GetDeformerGraph() : nullptr;
	return Graph ? Graph->GetPathName() : FString();
}

bool UMLDeformerScriptingSubsystem::SetDeformerGraph(UMLDeformerAsset* Asset, const FString& DeformerGraphPath)
{
	if (!ValidateAsset(Asset, TEXT("Asset")))
	{
		return false;
	}
	UMLDeformerModel* Model = Asset->GetModel();
	UMLDeformerVizSettings* VizSettings = Model->GetVizSettings();
	if (!VizSettings)
	{
		RaiseError(ErrorCode::NotSupported, TEXT("Asset"), TEXT("The model has no visualization settings."));
		return false;
	}
	UMeshDeformer* Graph = nullptr;
	if (!DeformerGraphPath.IsEmpty())
	{
		Graph = LoadObject<UMeshDeformer>(nullptr, *DeformerGraphPath);
		if (!Graph)
		{
			RaiseError(ErrorCode::NotFound, TEXT("DeformerGraphPath"), FString::Printf(TEXT("No mesh deformer asset at '%s'."), *DeformerGraphPath));
			return false;
		}
	}
	FProperty* Property = FindPropertyCaseInsensitive(VizSettings->GetClass(), TEXT("DeformerGraph"));
	Asset->Modify();
	VizSettings->Modify();
	VizSettings->PreEditChange(Property);
	VizSettings->SetDeformerGraph(Graph);
	if (Property)
	{
		NotifyPropertyChanged(Model, Property);
	}
	Asset->MarkPackageDirty();
	return true;
}

FString UMLDeformerScriptingSubsystem::ReadDeformedMesh(USkeletalMeshComponent* Component, const FString& OutputFilePath)
{
	if (!Component)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Component"), TEXT("Component is null."));
		return FString();
	}
	TArray<FVector3f> Positions;
	TArray<FVector3f> Normals;
	TArray<FVector3f> Tangents;
	FString Error;
	const int32 LODIndex = Component->GetPredictedLODLevel();
	// GPU skinning and deformer output only refresh when the component is drawn. The readback is synchronous, so a stale component
	// is reported as such and the editor viewports are invalidated so that the next call after a tick sees a fresh frame.
	const bool bWasRecentlyRendered = Component->WasRecentlyRendered(0.5f);
	if (!bWasRecentlyRendered && GEditor)
	{
		GEditor->RedrawAllViewports(false);
	}
	const bool bSuccess = ReadbackDeformerOutput(Component, LODIndex, Positions, Normals, Tangents, Error);
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("component"), Component->GetPathName());
	Result->SetNumberField(TEXT("lod"), LODIndex);
	Result->SetBoolField(TEXT("success"), bSuccess);
	Result->SetStringField(TEXT("stage"), TEXT("GPU deformer graph output buffers (positions and packed tangents) of the last rendered frame, read back from the render thread"));
	Result->SetStringField(TEXT("mesh_deformer"), Component->GetMeshDeformerInstance() ? TEXT("active") : TEXT("none"));
	Result->SetBoolField(TEXT("was_recently_rendered"), bWasRecentlyRendered);
	if (!bWasRecentlyRendered)
	{
		Result->SetStringField(TEXT("hint"), TEXT("The component was not drawn recently, so skinning and deformer output may be stale. Frame the actor in a realtime level viewport, let the editor tick, and read again."));
	}
	Result->SetNumberField(TEXT("last_render_time"), Component->GetLastRenderTime());
	if (!bSuccess)
	{
		Result->SetStringField(TEXT("error"), Error);
		return ToJsonString(Result);
	}
	Result->SetObjectField(TEXT("positions"), SummarizeVectors(Positions, false));
	Result->SetObjectField(TEXT("normals"), SummarizeVectors(Normals, true));
	Result->SetObjectField(TEXT("tangents"), SummarizeVectors(Tangents, true));
	int32 NumUnitNormals = 0;
	for (const FVector3f& Normal : Normals)
	{
		if (FMath::Abs(Normal.Length() - 1.0f) < 0.02f)
		{
			++NumUnitNormals;
		}
	}
	Result->SetNumberField(TEXT("unit_length_normals"), NumUnitNormals);
	if (!OutputFilePath.IsEmpty())
	{
		const bool bWritten = WriteVectorsToFile(OutputFilePath, Positions, Normals, Tangents);
		Result->SetBoolField(TEXT("file_written"), bWritten);
		Result->SetStringField(TEXT("file"), OutputFilePath);
		Result->SetStringField(TEXT("file_format"), TEXT("int32 magic 0x4D4C4431, int32 counts for positions, normals, tangents, then float32 xyz triplets in that order"));
	}
	return ToJsonString(Result);
}

FString UMLDeformerScriptingSubsystem::ReadPreviewDeformedMesh(UMLDeformerAsset* Asset, const FString& AnimSequencePath, int32 Frame, const FString& OutputFilePath)
{
	if (!ValidateAsset(Asset, TEXT("Asset")))
	{
		return FString();
	}
	FMLDeformerEditorToolkit* Toolkit = nullptr;
	FMLDeformerEditorModel* EditorModel = GetOrOpenEditorModel(Asset, &Toolkit);
	if (!EditorModel || !Toolkit)
	{
		return FString();
	}
	SetTestAnimation(Toolkit, EditorModel, AnimSequencePath);
	EditorModel->SetTestFrame(Frame, false);
	// Only a rendering viewport runs the deformer graph, so the asset editor is brought to the front before posing.
	Toolkit->BringToolkitToFront();
	PoseTestActor(EditorModel, Frame);
	FMLDeformerEditorActor* TestActor = EditorModel->FindEditorActor(ActorID_Test_MLDeformed);
	USkeletalMeshComponent* Component = TestActor ? TestActor->GetSkeletalMeshComponent() : nullptr;
	if (!Component)
	{
		RaiseError(ErrorCode::Failed, TEXT("Asset"), TEXT("The asset editor has no ML Deformed test actor."));
		return FString();
	}
	TSharedPtr<FJsonObject> Result;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(StartDeformedMeshReadback(Component, OutputFilePath));
	if (FJsonSerializer::Deserialize(Reader, Result) && Result)
	{
		FJob* Job = Jobs.Find(Result->GetStringField(TEXT("job_id")));
		if (Job)
		{
			Job->Asset = Asset;
			Job->Frame = Frame;
		}
		Result->SetNumberField(TEXT("frame"), Frame);
		return ToJsonString(Result.ToSharedRef());
	}
	return FString();
}

FString UMLDeformerScriptingSubsystem::StartDeformedMeshReadback(USkeletalMeshComponent* Component, const FString& OutputFilePath)
{
	if (!Component || !Component->IsRegistered())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Component"), TEXT("A registered skeletal mesh component is required."));
		return FString();
	}
	Component->MarkRenderDynamicDataDirty();
	if (GEditor)
	{
		GEditor->RedrawAllViewports(false);
	}
	// The deformer graph runs when the preview viewport renders, so the readback is deferred until frames have been drawn.
	const FString JobId = NewJobId();
	FJob& Job = Jobs.Add(JobId);
	Job.Type = TEXT("component_readback");
	Job.Status = TEXT("Running");
	Job.StartTime = FPlatformTime::Seconds();
	Job.PoseFrameCounter = GFrameCounter;
	const TWeakObjectPtr<USkeletalMeshComponent> WeakComponent = Component;
	const FString FilePath = OutputFilePath;
	Job.TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this, JobId, WeakComponent, FilePath](float)
	{
		FJob* FoundJob = Jobs.Find(JobId);
		if (!FoundJob)
		{
			PopUnthrottledEditor();
			return false;
		}
		++FoundJob->FramesSeen;
		if (FoundJob->FramesSeen < 3)
		{
			return true;
		}
		USkeletalMeshComponent* TickComponent = WeakComponent.Get();
		if (!TickComponent)
		{
			FoundJob->Status = TEXT("Failed");
			FoundJob->ResultJson = ToJsonString(MakeErrorObject(TEXT("ComponentMissing"), TEXT("The preview component disappeared.")));
			FoundJob->EndTime = FPlatformTime::Seconds();
			FoundJob->TickerHandle.Reset();
			PopUnthrottledEditor();
			return false;
		}
		UMLDeformerAsset* PreviewAsset = FoundJob->Asset.Get();
		if (PreviewAsset && !FoundJob->bPreviewPoseApplied)
		{
			FMLDeformerEditorModel* PreviewModel = GetOrOpenEditorModel(PreviewAsset, nullptr);
			if (!PreviewModel)
			{
				FoundJob->Status = TEXT("Failed");
				FoundJob->ResultJson = ToJsonString(MakeErrorObject(TEXT("EditorClosed"), TEXT("The preview model is unavailable.")));
				FoundJob->EndTime = FPlatformTime::Seconds();
				FoundJob->TickerHandle.Reset();
				PopUnthrottledEditor();
				return false;
			}
			PoseTestActor(PreviewModel, FoundJob->Frame);
			FoundJob->bPreviewPoseApplied = true;
			FoundJob->PoseFrameCounter = GFrameCounter;
			return true;
		}
		// The render stamp is compared against a baseline taken two frames after posing, so draws issued in the pose frame cannot count.
		if (GFrameCounter < FoundJob->PoseFrameCounter + 2)
		{
			return true;
		}
		if (!FoundJob->bRenderStampSettled)
		{
			FoundJob->RenderStampBaseline = TickComponent->GetLastRenderTime();
			FoundJob->bRenderStampSettled = true;
			return true;
		}
		const float LastRenderTime = TickComponent->GetLastRenderTime();
		const bool bRenderedAfterPose = LastRenderTime > FoundJob->RenderStampBaseline;
		if (!bRenderedAfterPose)
		{
			if (FPlatformTime::Seconds() - FoundJob->StartTime < 10.0)
			{
				return true;
			}
			FoundJob->Status = TEXT("Failed");
			FoundJob->ResultJson = ToJsonString(MakeErrorObject(TEXT("ViewportNotRendered"), TEXT("The component did not render after the pose was applied, so the GPU output would be stale. Keep the asset editor visible with realtime rendering enabled and retry.")));
			FoundJob->EndTime = FPlatformTime::Seconds();
			FoundJob->TickerHandle.Reset();
			PopUnthrottledEditor();
			return false;
		}
		FString ResultJson = ReadDeformedMesh(TickComponent, FilePath);
		FoundJob = Jobs.Find(JobId);
		if (FoundJob)
		{
			const bool bSucceeded = ResultJson.Contains(TEXT("\"success\":true"));
			if (bSucceeded)
			{
				TSharedPtr<FJsonObject> ResultObject;
				const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ResultJson);
				if (FJsonSerializer::Deserialize(Reader, ResultObject) && ResultObject.IsValid())
				{
					ResultObject->SetBoolField(TEXT("rendered_after_pose"), true);
					ResultObject->SetNumberField(TEXT("animation_position_seconds"), TickComponent->GetPosition());
					ResultObject->SetBoolField(TEXT("preview_pose_reapplied"), FoundJob->bPreviewPoseApplied);
					ResultObject->SetNumberField(TEXT("render_stamp_after_pose"), LastRenderTime);
					ResultObject->SetNumberField(TEXT("render_stamp_baseline"), FoundJob->RenderStampBaseline);
					ResultJson = ToJsonString(ResultObject.ToSharedRef());
				}
			}
			if (!bSucceeded && FPlatformTime::Seconds() - FoundJob->StartTime < 10.0)
			{
				return true;
			}
			FoundJob->ResultJson = ResultJson;
			FoundJob->Status = bSucceeded ? TEXT("Succeeded") : TEXT("Failed");
			FoundJob->EndTime = FPlatformTime::Seconds();
			FoundJob->TickerHandle.Reset();
		}
		PopUnthrottledEditor();
		return false;
	}), 0.0f);
	PushUnthrottledEditor();
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("job_id"), JobId);
	Result->SetStringField(TEXT("status"), Job.Status);
	Result->SetStringField(TEXT("note"), TEXT("The preview viewport must render for the deformer graph to run; poll GetJobStatus. The job fails after 10 seconds without a render after the pose or without deformer output."));
	return ToJsonString(Result);
}

FString UMLDeformerScriptingSubsystem::ReadGroundTruthPositions(
	UMLDeformerAsset* Asset,
	const FString& GeometryCachePath,
	int32 Frame,
	const FString& OutputFilePath)
{
	UMLDeformerModel* Model = Asset ? Asset->GetModel() : nullptr;
	UGeometryCache* Cache = LoadObject<UGeometryCache>(nullptr, *GeometryCachePath);
	if (!Model || !Cache || Frame < 0 || OutputFilePath.IsEmpty())
	{
		return ToJsonString(MakeErrorObject(TEXT("InvalidArgument"), TEXT("An asset, geometry cache, nonnegative frame and output path are required.")));
	}
	USkeletalMesh* Mesh = Model->GetSkeletalMesh();
	if (!Mesh)
	{
		return ToJsonString(MakeErrorObject(TEXT("InvalidArgument"), TEXT("The model has no skeletal mesh.")));
	}
	TArray<FMLDeformerGeomCacheMeshMapping> Mappings;
	TArray<FString> FailedMeshes;
	TArray<FString> MismatchedMeshes;
	GenerateGeomCacheMeshMappings(Mesh, Cache, Mappings, FailedMeshes, MismatchedMeshes, true);
	const TArray<int32>& VertexMap = Model->GetVertexMap();
	TArray<FVector3f> ImportedPositions;
	ImportedPositions.SetNumZeroed(Model->GetNumBaseMeshVerts());
	TBitArray<> ValidImportedVertices(false, ImportedPositions.Num());
	for (const FMLDeformerGeomCacheMeshMapping& Mapping : Mappings)
	{
		UGeometryCacheTrack* Track = Cache->Tracks.IsValidIndex(Mapping.TrackIndex) ? Cache->Tracks[Mapping.TrackIndex].Get() : nullptr;
		FGeometryCacheMeshData MeshData;
		if (!Track || !Track->GetMeshDataAtSampleIndex(Frame, MeshData))
		{
			continue;
		}
		for (int32 VertexIndex = 0; VertexIndex < Mapping.SkelMeshToTrackVertexMap.Num(); ++VertexIndex)
		{
			const int32 TrackVertex = Mapping.SkelMeshToTrackVertexMap[VertexIndex];
			if (!MeshData.Positions.IsValidIndex(TrackVertex) || !Mapping.ImportedVertexToRenderVertexMap.IsValidIndex(VertexIndex))
			{
				continue;
			}
			const int32 RenderVertex = Mapping.ImportedVertexToRenderVertexMap[VertexIndex];
			if (!VertexMap.IsValidIndex(RenderVertex))
			{
				continue;
			}
			const int32 ImportedVertex = VertexMap[RenderVertex];
			if (!ImportedPositions.IsValidIndex(ImportedVertex))
			{
				continue;
			}
			const FVector3f Position(Model->GetAlignmentTransform().TransformPosition(FVector(MeshData.Positions[TrackVertex])));
			if (!Position.ContainsNaN())
			{
				ImportedPositions[ImportedVertex] = Position;
				ValidImportedVertices[ImportedVertex] = true;
			}
		}
	}
	TArray<FVector3f> Positions;
	Positions.SetNumZeroed(VertexMap.Num());
	int32 NumValid = 0;
	for (int32 RenderVertex = 0; RenderVertex < VertexMap.Num(); ++RenderVertex)
	{
		const int32 ImportedVertex = VertexMap[RenderVertex];
		if (ImportedPositions.IsValidIndex(ImportedVertex) && ValidImportedVertices[ImportedVertex])
		{
			Positions[RenderVertex] = ImportedPositions[ImportedVertex];
			++NumValid;
		}
	}
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	const bool bComplete = !Positions.IsEmpty() && NumValid == Positions.Num() && FailedMeshes.IsEmpty() && MismatchedMeshes.IsEmpty();
	const TArray<FVector3f> EmptyVectors;
	const bool bWritten = bComplete && WriteVectorsToFile(OutputFilePath, Positions, EmptyVectors, EmptyVectors);
	Result->SetBoolField(TEXT("success"), bWritten);
	Result->SetNumberField(TEXT("frame"), Frame);
	Result->SetNumberField(TEXT("coverage"), Positions.IsEmpty() ? 0.0 : static_cast<double>(NumValid) / Positions.Num());
	Result->SetNumberField(TEXT("num_render_vertices"), Positions.Num());
	Result->SetStringField(TEXT("coordinate_space"), TEXT("Aligned skeletal mesh component space, centimeters, LOD0 render vertex order"));
	Result->SetStringField(TEXT("file"), OutputFilePath);
	Result->SetBoolField(TEXT("file_written"), bWritten);
	if (!bComplete)
	{
		Result->SetStringField(TEXT("error"), TEXT("The cache did not provide complete finite ground truth for this mesh and frame."));
	}
	return ToJsonString(Result);
}


namespace UE::MLDeformer::Scripting
{
	static TSharedRef<FJsonObject> DescribeDebugActor(AActor* Actor)
	{
		TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		UWorld* World = Actor ? Actor->GetWorld() : nullptr;
		Result->SetStringField(TEXT("actor"), GetPathNameSafe(Actor));
		Result->SetStringField(TEXT("world"), GetPathNameSafe(World));
		const FWorldContext* Context = World && GEngine ? GEngine->GetWorldContextFromWorld(World) : nullptr;
		Result->SetNumberField(TEXT("pie_instance"), Context ? Context->PIEInstance : INDEX_NONE);
		Result->SetNumberField(TEXT("net_mode"), World ? static_cast<int32>(World->GetNetMode()) : INDEX_NONE);
		return Result;
	}

	static TArray<TSharedPtr<FJsonValue>> DebugPoseToJson(const TArray<FTransform>& Transforms)
	{
		TArray<TSharedPtr<FJsonValue>> Poses;
		Poses.Reserve(Transforms.Num());
		for (const FTransform& Transform : Transforms)
		{
			const FVector Translation = Transform.GetTranslation();
			const FQuat Rotation = Transform.GetRotation();
			const FVector Scale = Transform.GetScale3D();
			TArray<TSharedPtr<FJsonValue>> Values;
			Values.Reserve(10);
			for (double Value : {Translation.X, Translation.Y, Translation.Z, Rotation.X, Rotation.Y, Rotation.Z, Rotation.W, Scale.X, Scale.Y, Scale.Z})
			{
				Values.Add(MakeShared<FJsonValueNumber>(Value));
			}
			Poses.Add(MakeShared<FJsonValueArray>(MoveTemp(Values)));
		}
		return Poses;
	}
}

FString UMLDeformerScriptingSubsystem::ListDebugSources(UMLDeformerAsset* Asset)
{
	FMLDeformerEditorToolkit* Toolkit = nullptr;
	FMLDeformerEditorModel* EditorModel = GetOrOpenEditorModel(Asset, &Toolkit);
	if (!EditorModel || !Toolkit)
	{
		return FString();
	}
	TSharedPtr<SMLDeformerDebugSelectionWidget> Widget = Toolkit->GetDebugWidget();
	if (!Widget)
	{
		RaiseError(ErrorCode::NotFound, TEXT("Asset"), TEXT("The debug selector is unavailable."));
		return FString();
	}
	Widget->Refresh();
	TArray<TSharedPtr<FJsonValue>> Sources;
	for (const TSharedPtr<FMLDeformerDebugActor>& Item : Widget->GetActors())
	{
		AActor* Actor = Item ? Item->Actor.Get() : nullptr;
		if (Actor)
		{
			Sources.Add(MakeShared<FJsonValueObject>(DescribeDebugActor(Actor)));
		}
	}
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetArrayField(TEXT("sources"), Sources);
	return ToJsonString(Result);
}

FString UMLDeformerScriptingSubsystem::SetDebugSource(UMLDeformerAsset* Asset, AActor* Actor)
{
	FMLDeformerEditorToolkit* Toolkit = nullptr;
	FMLDeformerEditorModel* EditorModel = GetOrOpenEditorModel(Asset, &Toolkit);
	if (!EditorModel || !Toolkit)
	{
		return FString();
	}
	TSharedPtr<SMLDeformerDebugSelectionWidget> Widget = Toolkit->GetDebugWidget();
	if (!Widget || (Actor && !IsValid(Actor)))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Actor"), TEXT("The debug selector or actor is unavailable."));
		return FString();
	}
	if (!Widget->SelectDebugActor(Actor))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Actor"), TEXT("The actor is not a compatible live PIE source."));
		return FString();
	}
	if (Actor)
	{
		Toolkit->SwitchVizMode(EMLDeformerVizMode::TestData);
	}
	return GetDebugSourceState(Asset);
}

FString UMLDeformerScriptingSubsystem::GetDebugSourceState(UMLDeformerAsset* Asset)
{
	FMLDeformerEditorToolkit* Toolkit = nullptr;
	FMLDeformerEditorModel* EditorModel = GetOrOpenEditorModel(Asset, &Toolkit);
	if (!EditorModel || !Toolkit)
	{
		return FString();
	}
	TSharedPtr<SMLDeformerDebugSelectionWidget> Widget = Toolkit->GetDebugWidget();
	if (Widget)
	{
		Widget->Refresh();
	}
	AActor* Actor = Toolkit->GetDebugActor();
	TSharedRef<FJsonObject> Result = DescribeDebugActor(Actor);
	Result->SetBoolField(TEXT("active"), Actor != nullptr);
	Result->SetArrayField(TEXT("source_pose"), DebugPoseToJson(Toolkit->GetDebugActorComponentSpaceTransforms()));
	TArray<TSharedPtr<FJsonValue>> Previews;
	Previews.Reserve(EditorModel->GetEditorActors().Num());
	for (const FMLDeformerEditorActor* Preview : EditorModel->GetEditorActors())
	{
		if (!Preview)
		{
			continue;
		}
		const USkeletalMeshComponent* Component = Preview->GetSkeletalMeshComponent();
		TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
		Item->SetNumberField(TEXT("role"), Preview->GetTypeID());
		Item->SetStringField(TEXT("actor"), GetPathNameSafe(Preview->GetActor()));
		Item->SetStringField(TEXT("component"), GetPathNameSafe(Component));
		Item->SetNumberField(TEXT("mesh_offset_factor"), Preview->GetMeshOffsetFactor());
		Item->SetBoolField(TEXT("visible"), Preview->IsVisible());
		if (Component)
		{
			Item->SetArrayField(TEXT("pose"), DebugPoseToJson(Component->GetComponentSpaceTransforms()));
		}
		Previews.Add(MakeShared<FJsonValueObject>(Item));
	}
	Result->SetArrayField(TEXT("previews"), Previews);
	return ToJsonString(Result);
}

FString UMLDeformerScriptingSubsystem::RegenerateDefaultMasks(UMLDeformerAsset* Asset, int32 HierarchyDepth)
{
	if (HierarchyDepth < 1 || HierarchyDepth > 64)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("HierarchyDepth"), TEXT("Use a depth between 1 and 64."));
		return FString();
	}
	FMLDeformerEditorModel* EditorModel = GetOrOpenEditorModel(Asset, nullptr);
	if (!EditorModel)
	{
		return FString();
	}
	if (!EditorModel->RegenerateDefaultMasks(HierarchyDepth))
	{
		RaiseError(ErrorCode::NotSupported, TEXT("Asset"), TEXT("The model does not support generated authoring masks."));
		return FString();
	}
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), true);
	Result->SetNumberField(TEXT("hierarchy_depth"), HierarchyDepth);
	Result->SetObjectField(TEXT("model"), ExportObjectSettings(Asset ? Asset->GetModel() : nullptr));
	return ToJsonString(Result);
}
