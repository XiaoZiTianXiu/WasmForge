// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/JsonConversion.h"

#include "Dom/JsonValue.h"
#include "Misc/AssertionMacros.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Templates/Function.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"

namespace UE::ToolsetRegistry::Internal
{
	TSharedPtr<FJsonObject> JsonStringToJsonObject(const FString& JsonString)
	{
		TSharedPtr<FJsonObject> ReturnJsonObject;
		if (!JsonString.IsEmpty())
		{
			const TSharedRef<TJsonReader<>> JsonReader =
				TJsonReaderFactory<>::Create(JsonString);
			TSharedPtr<FJsonObject> JsonObject;
			if (FJsonSerializer::Deserialize(JsonReader, JsonObject))
			{
				ReturnJsonObject = JsonObject;
			}
		}
		return ReturnJsonObject;
	}

	TSharedRef<FJsonObject> JsonObjectOrEmpty(TSharedPtr<FJsonObject> JsonObject)
	{
		return JsonObject ? JsonObject.ToSharedRef() : MakeShared<FJsonObject>();
	}

	TSharedPtr<FJsonValue> JsonStringToJsonValue(const FString& JsonString)
	{
		// Work around JSON deserialization's lack of support for loading values from strings
		// by wrapping in a temporary object.
		TSharedPtr<FJsonValue> ReturnJsonValue;
		if (!JsonString.IsEmpty())
		{
			static const FString Key = TEXT("__key");
			TSharedPtr<FJsonObject> JsonObject =
				JsonStringToJsonObject(
					FString::Printf(TEXT(R"json({"%s": %s})json"), *Key, *JsonString));
			if (JsonObject)
			{
				ReturnJsonValue = JsonObject->Values.FindAndRemoveChecked(*Key);
			}
		}
		return ReturnJsonValue;
	}

	namespace
	{
		using FJsonPrintPolicy = TCondensedJsonPrintPolicy<TCHAR>;
		using FJsonWriterFactory = TJsonWriterFactory<FJsonPrintPolicy::CharType, FJsonPrintPolicy>;
		using FJsonWriter = TJsonWriter<FJsonPrintPolicy::CharType, FJsonPrintPolicy>;

		FString WithJsonWriter(TFunction<void(TSharedRef<FJsonWriter>)> Apply)
		{
			FString JsonString;
			TSharedRef<FJsonWriter> JsonWriter = FJsonWriterFactory::Create(&JsonString);
			Apply(JsonWriter);
			return JsonString;
		}
	}

	FString JsonToString(const TSharedRef<FJsonObject> JsonObject)
	{
		return WithJsonWriter(
			[JsonObject](auto JsonWriter) -> void
			{
				FJsonSerializer::Serialize(JsonObject, JsonWriter);
			});
	}

	FString JsonToString(const TSharedRef<FJsonValue> JsonValue)
	{
		FString JsonString = WithJsonWriter(
			[JsonValue](auto JsonWriter) -> void
			{
				FJsonSerializer::Serialize(JsonValue, TEXT(""), JsonWriter);
			});
		return JsonString;
	}

	TSharedPtr<FJsonValue> RestoreSchemaKeyCase(const TSharedPtr<FJsonValue>& Value, const TSharedPtr<FJsonObject>& Schema)
	{
		if (!Value.IsValid() || !Schema.IsValid())
		{
			return Value;
		}
		if (Value->Type == EJson::Array)
		{
			const TSharedPtr<FJsonObject>* ItemsSchema = nullptr;
			if (!Schema->TryGetObjectField(TEXT("items"), ItemsSchema))
			{
				return Value;
			}
			TArray<TSharedPtr<FJsonValue>> Restored;
			for (const TSharedPtr<FJsonValue>& Element : Value->AsArray())
			{
				Restored.Add(RestoreSchemaKeyCase(Element, *ItemsSchema));
			}
			return MakeShared<FJsonValueArray>(MoveTemp(Restored));
		}
		if (Value->Type != EJson::Object)
		{
			return Value;
		}

		const TSharedPtr<FJsonObject>* PropertiesSchema = nullptr;
		const TSharedPtr<FJsonObject>* AdditionalPropertiesSchema = nullptr;
		Schema->TryGetObjectField(TEXT("properties"), PropertiesSchema);
		Schema->TryGetObjectField(TEXT("additionalProperties"), AdditionalPropertiesSchema);
		if (!PropertiesSchema && !AdditionalPropertiesSchema)
		{
			return Value;
		}

		const TSharedRef<FJsonObject> Restored = MakeShared<FJsonObject>();
		for (const auto& Field : Value->AsObject()->Values)
		{
			FStringView RestoredName(*Field.Key);
			TSharedPtr<FJsonObject> FieldSchema;

			// Map keys are data, not property names. So they keep their case as is
			if (!AdditionalPropertiesSchema)
			{
				const FSetElementId PropertyId = (*PropertiesSchema)->Values.FindId(Field.Key);
				if (PropertyId.IsValidId())
				{
					// Schema keys match case-insensitively; the stored key is the declared spelling.
					const auto& Property = (*PropertiesSchema)->Values.Get(PropertyId);
					const TSharedPtr<FJsonObject>* PropertySchema = nullptr;
					RestoredName = *Property.Key;
					FieldSchema = Property.Value.IsValid() && Property.Value->TryGetObject(PropertySchema) ? *PropertySchema : TSharedPtr<FJsonObject>();
				}
			}
			else
			{
				FieldSchema = *AdditionalPropertiesSchema;
			}

			//Both structs and maps need to fixup the values, so recurse
			Restored->SetField(RestoredName, RestoreSchemaKeyCase(Field.Value, FieldSchema));
		}
		return MakeShared<FJsonValueObject>(Restored);
	}
}