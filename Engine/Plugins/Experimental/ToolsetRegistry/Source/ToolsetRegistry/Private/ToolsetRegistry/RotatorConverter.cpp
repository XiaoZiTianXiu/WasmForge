// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RotatorConverter.h"

#include "Dom/JsonValue.h"
#include "JsonObjectConverter.h"
#include "Math/Rotator.h"
#include "Misc/DefaultValueHelper.h"
#include "ToolsetRegistry/JsonConversion.h"
#include "UObject/UnrealType.h"

namespace UE::ToolsetRegistry
{
	FString FToolsetRotatorConverter::GetName() const
	{
		static FString Name(TEXT("RotatorConverter"));
		return Name;
	}

	bool FToolsetRotatorConverter::CanConvertProperty(TNotNull<const FProperty*> Property)
	{
		const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
		return StructProperty && StructProperty->Struct == TBaseStructure<FRotator>::Get();
	}

	TSharedPtr<FJsonObject> FToolsetRotatorConverter::PropertyToJsonSchema(
		TNotNull<const FProperty*> Property)
	{
		return RotatorJsonSchema(Property);
	}

	TSharedPtr<FJsonValue> FToolsetRotatorConverter::PropertyToDefault(
		TNotNull<const FProperty*> Property, const FString& DefaultString)
	{
		FRotator DefaultRotator = FRotator::ZeroRotator;
		// UHT records a C++ default as "Pitch,Yaw,Roll", which ImportText rejects
		if (!DefaultString.IsEmpty() && !FDefaultValueHelper::ParseRotator(DefaultString, DefaultRotator))
		{
			Property->ImportText_Direct(*DefaultString, &DefaultRotator, nullptr, PPF_None);
		}
		return RotatorToJson(DefaultRotator);
	}

	TSharedPtr<FJsonValue> FToolsetRotatorConverter::PropertyToJsonData(
		TNotNull<FProperty*> Property, const void* Value)
	{
		return RotatorToJson(*static_cast<const FRotator*>(Value));
	}

	FToolsetJsonImportResult FToolsetRotatorConverter::JsonDataToProperty(
		const TSharedPtr<FJsonValue>& JsonValue, TNotNull<FProperty*> Property,
		void* OutValue, const FToolsetJsonImportContext& Context)
	{
		const TSharedPtr<FJsonObject>* ParsedObject = nullptr;
		if (!JsonValue->TryGetObject(ParsedObject) || !ParsedObject || !ParsedObject->IsValid())
		{
			if (Context.OutDiagnostics)
			{
				Context.OutDiagnostics->Add(FJsonImportDiagnostic{
					EJsonImportDiagnosticKind::TypeMismatch, FString(), nullptr, Property, FString(), JsonValue->Type });
			}
			return FToolsetJsonImportResult::Rejected(FString::Printf(
				TEXT("%s is not a JSON object for rotator property '%s'"),
				*Internal::JsonToString(JsonValue.ToSharedRef()), *Property->GetName()));
		}

		// A rotator in any other shape, such as {pitch, yaw, roll}, is the default struct import's to read.
		return ImportLeftUpForwardRotator(
			*ParsedObject, *static_cast<FRotator*>(OutValue), Context.OutDiagnostics, Context.ImportFlags);
	}
}
