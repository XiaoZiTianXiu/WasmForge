// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/ToolsetJsonSchema.h"

#include "Containers/StringView.h"
#include "Dom/JsonValue.h"
#include "Misc/Optional.h"

#include "ToolsetRegistry/JsonConversion.h"

namespace UE::ToolsetRegistry
{
	TOptional<FString> FToolsetJsonSchema::TryGetToolName(const TSharedPtr<FJsonValue>& ToolValue)
	{
		const TSharedPtr<FJsonObject>* ToolObject = nullptr;
		FString Name;
		if (ToolValue->TryGetObject(ToolObject) &&
			(*ToolObject)->TryGetStringField(TEXT("name"), Name))
		{
			return Name;
		}
		return {};
	}

	FString FToolsetJsonSchema::ToJsonString() const
	{
		if (!Object.IsValid())
		{
			return FString();
		}
		return Internal::JsonToString(Object.ToSharedRef());
	}

	FString FToolsetJsonSchema::GetToolsetName() const
	{
		FString Name;
		if (Object.IsValid())
		{
			Object->TryGetStringField(TEXTVIEW("name"), Name);
		}
		return Name;
	}

	FString ToJsonArrayString(TArrayView<const FToolsetJsonSchema> Schemas)
	{
		TArray<FString> Serialised;
		Serialised.Reserve(Schemas.Num());
		for (const FToolsetJsonSchema& Schema : Schemas)
		{
			if (!Schema.IsEmpty())
			{
				Serialised.Add(Schema.ToJsonString());
			}
		}
		return TEXT("[") + FString::Join(Serialised, TEXT(",")) + TEXT("]");
	}

	TArray<FString> FToolsetJsonSchema::ListToolNames() const
	{
		const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
		if (!Object.IsValid() || !Object->TryGetArrayField(TEXT("tools"), Tools))
		{
			return {};
		}

		TArray<FString> ToolNames;
		ToolNames.Reserve(Tools->Num());
		for (const TSharedPtr<FJsonValue>& ToolValue : *Tools)
		{
			if (TOptional<FString> Name = TryGetToolName(ToolValue))
			{
				ToolNames.Add(Name.GetValue());
			}
		}
		return ToolNames;
	}
}
