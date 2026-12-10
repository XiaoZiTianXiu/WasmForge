// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GuidConverter.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/Guid.h"
#include "ToolsetRegistry/JsonConversion.h"
#include "ToolsetRegistry/Module.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"

namespace UE::ToolsetRegistry
{
	namespace
	{
		/**
		 * Whether the property holds an FGuid, or a struct derived from FGuid that adds nothing to it, such as a typed
		 * id: its value is then the GUID alone. A derived struct with members of its own keeps the default conversion,
		 * which would otherwise drop them.
		 */
		bool IsGuidProperty(TNotNull<const FProperty*> Property)
		{
			const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
			const UScriptStruct* GuidStruct = TBaseStructure<FGuid>::Get();
			return StructProperty
				&& (StructProperty->Struct == GuidStruct
					|| (StructProperty->Struct->IsChildOf(GuidStruct) && StructProperty->Struct->GetStructureSize() == GuidStruct->GetStructureSize()));
		}
	}

	FString FToolsetGuidConverter::GetName() const
	{
		static FString Name(TEXT("GuidConverter"));
		return Name;
	}

	bool FToolsetGuidConverter::CanConvertProperty(TNotNull<const FProperty*> Property)
	{
		return IsGuidProperty(Property);
	}

	TSharedPtr<FJsonObject> FToolsetGuidConverter::PropertyToJsonSchema(TNotNull<const FProperty*> Property)
	{
		TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
		Schema->SetStringField(TEXT("type"), TEXT("string"));
		// No "description": the 8-4-4-4-12 form is already stated machine-readably by "pattern",
		// and this schema sits in a property's slot, where prose would shadow what that property
		// documents about itself.
		Schema->SetStringField(TEXT("pattern"), TEXT("^[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}$"));
		return Schema;
	}

	TSharedPtr<FJsonValue> FToolsetGuidConverter::PropertyToDefault(TNotNull<const FProperty*> Property, const FString& DefaultString)
	{
		FGuid DefaultGuid;
		if (!DefaultString.IsEmpty())
		{
			if (Property->ImportText_Direct(*DefaultString, &DefaultGuid, nullptr, PPF_None) == nullptr)
			{
				UE_LOGF(LogToolsetRegistry, Warning,
					"Failed to parse default GUID '%ls' for property '%ls'; using zero GUID.",
					*DefaultString, *Property->GetName());
			}
		}
		return MakeShared<FJsonValueString>(DefaultGuid.ToString(EGuidFormats::DigitsWithHyphensLower));
	}

	TSharedPtr<FJsonValue> FToolsetGuidConverter::PropertyToJsonData(TNotNull<FProperty*> Property, const void* Value)
	{
		const FGuid& Guid = *static_cast<const FGuid*>(Value);
		return MakeShared<FJsonValueString>(Guid.ToString(EGuidFormats::DigitsWithHyphensLower));
	}

	FToolsetJsonImportResult FToolsetGuidConverter::JsonDataToProperty(const TSharedPtr<FJsonValue>& JsonValue, TNotNull<FProperty*> Property, void* OutValue, const FToolsetJsonImportContext& Context)
	{
		if (!JsonValue.IsValid())
		{
			return FToolsetJsonImportResult::Rejected(FString::Printf(
				TEXT("null JSON value for property '%s'"), *Property->GetName()));
		}

		if (JsonValue->Type == EJson::String)
		{
			FGuid ParsedGuid;
			if (FGuid::ParseExact(JsonValue->AsString(), EGuidFormats::DigitsWithHyphens, ParsedGuid))
			{
				*static_cast<FGuid*>(OutValue) = ParsedGuid;
				return FToolsetJsonImportResult::Imported();
			}
		}

		return FToolsetJsonImportResult::Rejected(FString::Printf(
			TEXT("'%s' is not a valid 8-4-4-4-12 hyphenated GUID for property '%s'"),
			*Internal::JsonToString(JsonValue.ToSharedRef()), *Property->GetName()));
	}
}
