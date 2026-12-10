// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraToolsetJsonConverters.h"

#include "NiagaraTypes.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/ScopeExit.h"

#include "JsonObjectConverter.h"
#include "JsonSchema/JsonSchemaGenerator.h"

#include "NiagaraExternalSystemEditorUtilities.h"

#include "StructUtilsMetadata.h"
#include "UObject/UObjectIterator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NiagaraToolsetJsonConverters)

#define LOCTEXT_NAMESPACE "NiagaraToolsetJsonConverters"

namespace NiagaraToolsetJsonConvertersPrivate
{
	bool IsTypeDefinitionHandle(const FProperty* Property)
	{
		const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
		return StructProperty && StructProperty->Struct == FNiagaraTypeDefinitionHandle::StaticStruct();
	}
}


FString FToolsetNiagaraTypeDefinitionConverter::GetName() const
{
	static FString Name(TEXT("ToolsetNiagaraTypeDefinition"));
	return Name;
}

bool FToolsetNiagaraTypeDefinitionConverter::CanConvertProperty(TNotNull<const FProperty*> Property)
{
	if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
	{
		if (const UScriptStruct* ScriptStruct = StructProperty->Struct)
		{
			return ScriptStruct == FNiagaraTypeDefinition::StaticStruct() || ScriptStruct == FNiagaraTypeDefinitionHandle::StaticStruct();
		}
	}
	return false;
}

TSharedPtr<FJsonObject> FToolsetNiagaraTypeDefinitionConverter::PropertyToJsonSchema(TNotNull<const FProperty*> Property)
{
	return ToolsetStructToJsonSchema(FToolsetNiagaraTypeDefinition::StaticStruct());
}

TSharedPtr<FJsonValue> FToolsetNiagaraTypeDefinitionConverter::PropertyToDefault(TNotNull<const FProperty*> Property, const FString& DefaultString)
{
	//TODO:
	return MakeShared<FJsonValueNull>();
}

TSharedPtr<FJsonValue> FToolsetNiagaraTypeDefinitionConverter::PropertyToJsonData(TNotNull<FProperty*> Property, const void* Value)
{
	using namespace NiagaraToolsetJsonConvertersPrivate;

	if (Value == nullptr)
	{
		return nullptr;
	}

	const bool bIsHandle = IsTypeDefinitionHandle(Property);
	const FNiagaraTypeDefinition* InData = bIsHandle ? &**static_cast<const FNiagaraTypeDefinitionHandle*>(Value) : static_cast<const FNiagaraTypeDefinition*>(Value);
	if (bIsHandle && !InData->IsValid())
	{
		return MakeShared<FJsonValueNull>();
	}

	FToolsetNiagaraTypeDefinition ToolsetTypeDef;
	ToolsetTypeDef.ClassStructOrEnum = InData->ClassStructOrEnum;
	ToolsetTypeDef.bIsStatic = InData->IsStatic();

	if (TSharedPtr<FJsonObject> JsonObject = ToolsetStructToJsonData(
		FToolsetNiagaraTypeDefinition::StaticStruct(), &ToolsetTypeDef))
	{
		return MakeShared<FJsonValueObject>(JsonObject);
	}

	return MakeShared<FJsonValueNull>();
}

UE::ToolsetRegistry::FToolsetJsonImportResult FToolsetNiagaraTypeDefinitionConverter::JsonDataToProperty(const TSharedPtr<FJsonValue>& JsonValue, TNotNull<FProperty*> Property, void* OutValue, const UE::ToolsetRegistry::FToolsetJsonImportContext& Context)
{
	using namespace NiagaraToolsetJsonConvertersPrivate;

	auto Reject = [&Property](const FString& Problem)
	{
		return UE::ToolsetRegistry::FToolsetJsonImportResult::Rejected(FString::Printf(
			TEXT("%s for Property '%s'. Expected { \"classStructOrEnum\": { \"refPath\": <UScriptStruct, UClass, or UEnum path> } } (e.g. /Script/Niagara.NiagaraFloat, /Script/CoreUObject.LinearColor)."),
			*Problem, *Property->GetName()));
	};

	if (!ensure(OutValue != nullptr))
	{
		return UE::ToolsetRegistry::FToolsetJsonImportResult::Rejected(FString::Printf(TEXT("No value to import property '%s' into"), *Property->GetName()));
	}

	const bool bIsHandle = IsTypeDefinitionHandle(Property);
	if (bIsHandle && (!JsonValue.IsValid() || JsonValue->IsNull()))
	{
		*static_cast<FNiagaraTypeDefinitionHandle*>(OutValue) = FNiagaraTypeDefinitionHandle();
		return UE::ToolsetRegistry::FToolsetJsonImportResult::Imported();
	}

	TSharedPtr<FJsonObject> JsonObject = JsonValue.IsValid() ? JsonValue->AsObject() : nullptr;
	if (!JsonObject)
	{
		return Reject(TEXT("Value must be an object"));
	}

	FNiagaraTypeDefinition ImportedType;
	FNiagaraTypeDefinition* OutData = bIsHandle ? &ImportedType : static_cast<FNiagaraTypeDefinition*>(OutValue);
	ON_SCOPE_EXIT
	{
		if (bIsHandle && ImportedType.IsValid())
		{
			*static_cast<FNiagaraTypeDefinitionHandle*>(OutValue) = FNiagaraTypeDefinitionHandle(ImportedType);
		}
	};

	FToolsetNiagaraTypeDefinition ToolsetType;
	FText FailReason;
	if (!ToolsetJsonDataToStruct(JsonObject.ToSharedRef(), FToolsetNiagaraTypeDefinition::StaticStruct(), &ToolsetType,
		nullptr, nullptr, EJsonObjectImportFlags::None, &FailReason))
	{
		// A sub-converter (e.g. the refPath resolver) already gave a specific reason.
		return UE::ToolsetRegistry::FToolsetJsonImportResult::Rejected(FailReason.ToString());
	}

	if (UScriptStruct* ScriptStruct = Cast<UScriptStruct>(ToolsetType.ClassStructOrEnum))
	{
		*OutData = FNiagaraTypeDefinition(ScriptStruct, FNiagaraTypeDefinition::EAllowUnfriendlyStruct::Allow);
	}
	else if (ToolsetType.ClassStructOrEnum && (ToolsetType.ClassStructOrEnum->IsA<UClass>() || ToolsetType.ClassStructOrEnum->IsA<UEnum>()))
	{
		*OutData = FNiagaraTypeDefinition(ToolsetType.ClassStructOrEnum);
	}
	else
	{
		*OutData = FNiagaraTypeDefinition();
		return Reject(TEXT("'classStructOrEnum.refPath' is missing or does not resolve to a UScriptStruct, UClass, or UEnum"));
	}

	if (ToolsetType.bIsStatic)
	{
		*OutData = OutData->ToStaticDef();
	}

	return UE::ToolsetRegistry::FToolsetJsonImportResult::Imported();
}

//////////////////////////////////////////////////////////////////////////
// FNiagaraExt_InstancedValue Converter
// Handles JSON conversion for instanced struct values with auto-discovery of valid types
//////////////////////////////////////////////////////////////////////////

FString FToolsetNiagaraInstancedValueConverter::GetName() const
{
	static FString Name(TEXT("NiagaraInstancedValueConverter"));
	return Name;
}

bool FToolsetNiagaraInstancedValueConverter::CanConvertProperty(TNotNull<const FProperty*> Property)
{
	if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
	{
		if (const UScriptStruct* ScriptStruct = StructProperty->Struct)
		{
			return ScriptStruct->IsChildOf(FNiagaraExt_InstancedValue::StaticStruct());
		}
	}
	return false;
}

bool FToolsetNiagaraInstancedValueConverter::DerivedFrom(const UScriptStruct* Struct, const UScriptStruct* Base) const
{
	if (!Struct || !Base)
	{
		return false;
	}

	const UScriptStruct* CurrentStruct = Struct;
	while (CurrentStruct)
	{
		if (CurrentStruct == Base)
		{
			return true;
		}
		CurrentStruct = Cast<UScriptStruct>(CurrentStruct->GetSuperStruct());
	}
	return false;
}

FString FToolsetNiagaraInstancedValueConverter::GetStructDescription(const UScriptStruct* Struct) const
{
	if (!Struct)
	{
		return TEXT("");
	}

	FString Description = Struct->GetMetaData(TEXT("ToolTip"));
	if (Description.IsEmpty())
	{
		Description = FString::Printf(TEXT("Type: %s"), *Struct->GetName());
	}
	return Description;
}

void FToolsetNiagaraInstancedValueConverter::GetValidStructTypes(
	const FStructProperty* StructProperty, TArray<const UScriptStruct*>& OutStructs)
{
	if (!StructProperty)
	{
		return;
	}

	const UScriptStruct* ScriptStruct = StructProperty->Struct;

	FString BaseStructsMeta = StructProperty->GetMetaData(UE::StructUtils::Metadata::BaseStructName);
	if (BaseStructsMeta.IsEmpty())
	{
		BaseStructsMeta = ScriptStruct->GetMetaData(UE::StructUtils::Metadata::BaseStructName);
	}

	if (BaseStructsMeta.IsEmpty())
	{
		return;
	}

	TArray<const UScriptStruct*>* CachedTypes = DerivedTypesCache.Find(BaseStructsMeta);
	if (CachedTypes)
	{
		OutStructs.Append(*CachedTypes);
		return;
	}

	// Parse base struct paths (can be comma-separated list)
	TArray<FString> BaseStructPaths;
	BaseStructsMeta.ParseIntoArray(BaseStructPaths, TEXT(","), true);

	TArray<UScriptStruct*> BaseStructs;
	for (FString& BaseStructPath : BaseStructPaths)
	{
		BaseStructPath.TrimStartAndEndInline();
		UScriptStruct* BaseStruct = FindObject<UScriptStruct>(nullptr, *BaseStructPath);
		if (BaseStruct == nullptr)
		{
			BaseStruct = LoadObject<UScriptStruct>(nullptr, *BaseStructPath);
		}

		// Only include base structs marked with EDAIncludeStructsInSchema
		if (BaseStruct && BaseStruct->HasMetaData(TEXT("EDAIncludeStructsInSchema")))
		{
			BaseStructs.Add(BaseStruct);
		}
	}

	if (BaseStructs.Num() == 0)
	{
		return;
	}

	// Find all structs that derive from any of the base structs
	TArray<const UScriptStruct*> DiscoveredTypes;

	for (TObjectIterator<UScriptStruct> It; It; ++It)
	{
		const UScriptStruct* PossibleChildStruct = *It;

		// Skip structs marked with ExcludeBaseStruct (empty base structs)
		if (PossibleChildStruct->HasMetaData(TEXT("ExcludeBaseStruct")))
		{
			continue;
		}

		for (const UScriptStruct* Base : BaseStructs)
		{
			if (DerivedFrom(PossibleChildStruct, Base))
			{
				DiscoveredTypes.AddUnique(PossibleChildStruct);
				break;
			}
		}
	}

	// Cache the discovered types
	DerivedTypesCache.Add(BaseStructsMeta, DiscoveredTypes);

	// Add to output
	OutStructs.Append(DiscoveredTypes);
}

void FToolsetNiagaraInstancedValueConverter::GetAdditionalTypes(
	const FStructProperty* StructProperty, TArray<const UScriptStruct*>& OutStructs)
{
	if (!StructProperty)
	{
		return;
	}

	const UScriptStruct* ScriptStruct = StructProperty->Struct;

	FString AdditionalTypesMeta = StructProperty->GetMetaData(TEXT("AdditionalTypes"));
	if (AdditionalTypesMeta.IsEmpty() && ScriptStruct)
	{
		AdditionalTypesMeta = ScriptStruct->GetMetaData(TEXT("AdditionalTypes"));
	}

	if (AdditionalTypesMeta.IsEmpty())
	{
		return;
	}

	// Parse additional type paths (comma-separated)
	TArray<FString> AdditionalTypePaths;
	AdditionalTypesMeta.ParseIntoArray(AdditionalTypePaths, TEXT(","), true);

	for (FString& TypePath : AdditionalTypePaths)
	{
		TypePath.TrimStartAndEndInline();

		const UScriptStruct* AdditionalStruct = FindObject<UScriptStruct>(nullptr, *TypePath);
		if (AdditionalStruct == nullptr)
		{
			AdditionalStruct = LoadObject<UScriptStruct>(nullptr, *TypePath);
		}

		if (AdditionalStruct)
		{
			OutStructs.AddUnique(AdditionalStruct);
		}
	}
}

TSharedPtr<FJsonObject> FToolsetNiagaraInstancedValueConverter::BuildOneOfSchema(
	const TArray<const UScriptStruct*>& AllowedTypes, const FString& Description, int32 SpecializedTypeCount)
{
	TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> OneOfArray;

	for (const UScriptStruct* StructType : AllowedTypes)
	{
		TSharedPtr<FJsonObject> TypeSchema;

		if (ExpansionStack.Contains(StructType))
		{
			// Re-entering a struct already being expanded upstream — emit a terminal inline
			// stub instead of recursing. Keeps the schema free of $ref while still conveying
			// the recursion to consumers.
			TypeSchema = MakeRecursiveStubSchema(StructType);
		}
		else
		{
			ExpansionStack.Push(StructType);
			TypeSchema = ToolsetStructToJsonSchema(StructType);
			ExpansionStack.Pop();
		}

		if (TypeSchema.IsValid())
		{
			TypeSchema->SetStringField(TEXT("title"), StructType->GetPathName());

			FString StructDescription = GetStructDescription(StructType);
			if (!StructDescription.IsEmpty() && !TypeSchema->HasField(TEXT("description")))
			{
				TypeSchema->SetStringField(TEXT("description"), StructDescription);
			}

			OneOfArray.Add(MakeShared<FJsonValueObject>(TypeSchema));
		}
	}

	Schema->SetArrayField(TEXT("oneOf"), OneOfArray);

	FString EnhancedDescription = Description;
	if (SpecializedTypeCount > 0 && SpecializedTypeCount < AllowedTypes.Num())
	{
		EnhancedDescription += FString::Printf(
			TEXT(" The first %d type(s) are specialized types for this context. Additional types may also be valid depending on usage."),
			SpecializedTypeCount
		);
	}
	Schema->SetStringField(TEXT("description"), EnhancedDescription);

	return Schema;
}

TSharedPtr<FJsonObject> FToolsetNiagaraInstancedValueConverter::MakeRecursiveStubSchema(const UScriptStruct* Struct) const
{
	TSharedPtr<FJsonObject> Stub = MakeShared<FJsonObject>();
	Stub->SetStringField(TEXT("type"), TEXT("object"));

	if (!Struct)
	{
		Stub->SetStringField(TEXT("description"), TEXT("Recursive reference — same shape repeats to arbitrary depth."));
		return Stub;
	}

	// Build a brief field inventory from reflection so the stub carries enough information
	// for consumers to recognise the recursive shape without cross-referencing the enclosing oneOf.
	TArray<FString> FieldNames;
	for (TFieldIterator<FProperty> It(Struct); It; ++It)
	{
		FieldNames.Add(It->GetName());
	}

	const FString StructName = Struct->GetName();
	FString Description;
	if (FieldNames.Num() > 0)
	{
		Description = FString::Printf(
			TEXT("Recursive reference to %s — same shape repeats to arbitrary depth. Fields: %s."),
			*StructName, *FString::Join(FieldNames, TEXT(", ")));
	}
	else
	{
		Description = FString::Printf(
			TEXT("Recursive reference to %s — same shape repeats to arbitrary depth."),
			*StructName);
	}

	Stub->SetStringField(TEXT("description"), Description);
	return Stub;
}

TSharedPtr<FJsonObject> FToolsetNiagaraInstancedValueConverter::PropertyToJsonSchema(TNotNull<const FProperty*> Property)
{
	const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
	check(StructProperty);
	const UScriptStruct* ScriptStruct = StructProperty->Struct;
	check(ScriptStruct && ScriptStruct->IsChildOf(FNiagaraExt_InstancedValue::StaticStruct()));

	TSharedPtr<FJsonObject> Schema = ToolsetStructToJsonSchema(FNiagaraToolsetInstancedValue::StaticStruct());

	const TSharedPtr<FJsonObject>* PropertiesObj = nullptr;
	if (Schema->TryGetObjectField(TEXT("properties"), PropertiesObj))
	{
		TArray<const UScriptStruct*> AllowedTypes;

		// Priority 1: Auto-discover specialized types from BaseStruct metadata
		GetValidStructTypes(StructProperty, AllowedTypes);
		int32 SpecializedTypeCount = AllowedTypes.Num();

		// Priority 2: Add additional types from AdditionalTypes metadata
		GetAdditionalTypes(StructProperty, AllowedTypes);

		if (AllowedTypes.Num() == 0)
		{
			TSharedPtr<FJsonObject> FallbackSchema = MakeShared<FJsonObject>();
			FallbackSchema->SetStringField(TEXT("type"), TEXT("object"));
			FallbackSchema->SetStringField(TEXT("description"), TEXT("Instance of a struct. No specific types defined - check BaseStruct or AdditionalTypes metadata."));
			(*PropertiesObj)->SetObjectField(TEXT("value"), FallbackSchema);
		}
		else
		{
			FString Description = FString::Printf(
				TEXT("Holds the fields of the type named in the sibling 'struct.refPath' - put them here, not at the top level. Can be one of %d types."),
				AllowedTypes.Num());

			TSharedPtr<FJsonObject> ValueSchema = BuildOneOfSchema(AllowedTypes, Description, SpecializedTypeCount);
			(*PropertiesObj)->SetObjectField(TEXT("value"), ValueSchema);
		}

		// 'value' is injected above rather than declared on the wrapper struct, so add it to the
		// required set explicitly - both fields are mandatory, the value is never flattened to the top level.
		TArray<TSharedPtr<FJsonValue>> Required;
		Required.Add(MakeShared<FJsonValueString>(TEXT("struct")));
		Required.Add(MakeShared<FJsonValueString>(TEXT("value")));
		Schema->SetArrayField(TEXT("required"), Required);
	}

	return Schema;
}

TSharedPtr<FJsonValue> FToolsetNiagaraInstancedValueConverter::PropertyToDefault(TNotNull<const FProperty*> Property, const FString& DefaultString)
{
	// Return empty default for now
	TSharedPtr<FJsonObject> DefaultObject = MakeShared<FJsonObject>();
	return MakeShared<FJsonValueObject>(DefaultObject);
}

TSharedPtr<FJsonValue> FToolsetNiagaraInstancedValueConverter::PropertyToJsonData(TNotNull<FProperty*> Property, const void* Value)
{

	const FNiagaraExt_InstancedValue* InData = static_cast<const FNiagaraExt_InstancedValue*>(Value);
	if (InData == nullptr || !InData->IsValid())
	{
		return nullptr;
	}

	FNiagaraToolsetInstancedValue ToolsetInst;
	ToolsetInst.Struct = InData->GetScriptStruct();

	if (TSharedPtr<FJsonObject> OutJson = ToolsetStructToJsonData(
		FNiagaraToolsetInstancedValue::StaticStruct(), &ToolsetInst))
	{
		if (TSharedPtr<FJsonObject> ValueObj = ToolsetStructToJsonData(
			InData->GetScriptStruct(), InData->GetMemory()))
		{
			OutJson->SetObjectField(TEXT("value"), ValueObj);
			return MakeShared<FJsonValueObject>(OutJson);
		}
	}

	UKismetSystemLibrary::RaiseScriptError(FString::Printf(
		TEXT("Failed to convert FNiagaraExt_InstancedValue to JSON for Property %s."), *Property->GetName()));
	return MakeShared<FJsonValueNull>();
}

UE::ToolsetRegistry::FToolsetJsonImportResult FToolsetNiagaraInstancedValueConverter::JsonDataToProperty(const TSharedPtr<FJsonValue>& JsonValue, TNotNull<FProperty*> Property, void* OutValue, const UE::ToolsetRegistry::FToolsetJsonImportContext& Context)
{

	auto Reject = [this, &Property](const FString& Problem)
	{
		FString AllowedList;
		if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
		{
			TArray<const UScriptStruct*> AllowedTypes;
			GetValidStructTypes(StructProperty, AllowedTypes);
			GetAdditionalTypes(StructProperty, AllowedTypes);

			TArray<FString> RefPaths;
			for (const UScriptStruct* AllowedType : AllowedTypes)
			{
				RefPaths.Add(AllowedType->GetPathName());
			}
			AllowedList = FString::Join(RefPaths, TEXT(", "));
		}

		return UE::ToolsetRegistry::FToolsetJsonImportResult::Rejected(FString::Printf(
			TEXT("%s for Property '%s'. Expected { \"struct\": { \"refPath\": <type> }, \"value\": { <fields of type> } }. Valid refPaths: %s"),
			*Problem, *Property->GetName(), *AllowedList));
	};

	TSharedPtr<FJsonObject> JsonObject = JsonValue.IsValid() ? JsonValue->AsObject() : nullptr;
	if (!JsonObject)
	{
		return Reject(TEXT("Value must be an object"));
	}

	FNiagaraExt_InstancedValue* OutData = static_cast<FNiagaraExt_InstancedValue*>(OutValue);
	if (!ensure(OutData != nullptr))
	{
		return UE::ToolsetRegistry::FToolsetJsonImportResult::Rejected(FString::Printf(TEXT("No value to import property '%s' into"), *Property->GetName()));
	}

	FNiagaraToolsetInstancedValue ToolsetInstStruct;
	FText FailReason;
	if (!ToolsetJsonDataToStruct(JsonObject.ToSharedRef(), FNiagaraToolsetInstancedValue::StaticStruct(), &ToolsetInstStruct,
		nullptr, nullptr, EJsonObjectImportFlags::None, &FailReason))
	{
		// A sub-converter (e.g. the refPath resolver) already gave a specific reason.
		return UE::ToolsetRegistry::FToolsetJsonImportResult::Rejected(FailReason.ToString());
	}

	if (ToolsetInstStruct.Struct == nullptr)
	{
		return Reject(TEXT("Missing 'struct.refPath' naming the value type"));
	}

	const TSharedPtr<FJsonObject>* ValueObject = nullptr;
	if (!JsonObject->TryGetObjectField(TEXT("value"), ValueObject))
	{
		return Reject(TEXT("Missing 'value' object"));
	}

	OutData->InitializeAs(ToolsetInstStruct.Struct);
	FText ValueFailReason;
	if (!ToolsetJsonDataToStruct(ValueObject->ToSharedRef(), OutData->GetScriptStruct(), OutData->GetMutableMemory(),
		nullptr, nullptr, EJsonObjectImportFlags::None, &ValueFailReason))
	{
		return UE::ToolsetRegistry::FToolsetJsonImportResult::Rejected(FString::Printf(
			TEXT("'value' does not match the fields of %s for Property '%s': %s"),
			*ToolsetInstStruct.Struct->GetPathName(), *Property->GetName(), *ValueFailReason.ToString()));
	}

	return UE::ToolsetRegistry::FToolsetJsonImportResult::Imported();
}

#undef LOCTEXT_NAMESPACE
