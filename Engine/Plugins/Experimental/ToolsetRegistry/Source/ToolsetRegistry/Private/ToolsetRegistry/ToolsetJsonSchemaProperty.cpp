// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/ToolsetJsonSchemaProperty.h"

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Logging/LogMacros.h"
#include "Misc/OutputDevice.h"
#include "Misc/Parse.h"
#include "Serialization/Archive.h"
#include "Serialization/JsonTypes.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/PropertyPortFlags.h"

#include "ToolsetRegistry/JsonConversion.h"
#include "ToolsetRegistry/Module.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ToolsetJsonSchemaProperty)

namespace UE::ToolsetRegistry::Private
{
	static bool AreJsonValuesIdentical(const TSharedPtr<FJsonValue>& Value, const TSharedPtr<FJsonValue>& OtherValue);

	static bool AreJsonObjectsIdentical(const TSharedPtr<FJsonObject>& Object, const TSharedPtr<FJsonObject>& OtherObject)
	{
		if (Object == OtherObject)
		{
			return true;
		}

		if (!Object.IsValid() || !OtherObject.IsValid() || Object->Values.Num() != OtherObject->Values.Num())
		{
			return false;
		}

		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Field : Object->Values)
		{
			const TSharedPtr<FJsonValue>* OtherValue = OtherObject->Values.Find(Field.Key);
			if (!OtherValue || !AreJsonValuesIdentical(Field.Value, *OtherValue))
			{
				return false;
			}
		}

		return true;
	}

	static bool AreJsonValuesIdentical(const TSharedPtr<FJsonValue>& Value, const TSharedPtr<FJsonValue>& OtherValue)
	{
		if (Value == OtherValue)
		{
			return true;
		}

		// CompareEqual coerces scalar types, which would hide property changes.
		if (!Value.IsValid() || !OtherValue.IsValid() || Value->Type != OtherValue->Type)
		{
			return false;
		}

		if (Value->Type == EJson::Object)
		{
			return AreJsonObjectsIdentical(Value->AsObject(), OtherValue->AsObject());
		}

		if (Value->Type == EJson::Array)
		{
			const TArray<TSharedPtr<FJsonValue>>& Values = Value->AsArray();
			const TArray<TSharedPtr<FJsonValue>>& OtherValues = OtherValue->AsArray();
			if (Values.Num() != OtherValues.Num())
			{
				return false;
			}

			for (int32 Index = 0; Index < Values.Num(); ++Index)
			{
				if (!AreJsonValuesIdentical(Values[Index], OtherValues[Index]))
				{
					return false;
				}
			}

			return true;
		}

		return FJsonValue::CompareEqual(*Value, *OtherValue);
	}

	static FToolsetJsonSchema SchemaFromText(const FString& SchemaText)
	{
		if (SchemaText.IsEmpty())
		{
			return FToolsetJsonSchema();
		}

		const TSharedPtr<FJsonObject> Parsed = Internal::JsonStringToJsonObject(SchemaText);
		return Parsed.IsValid() ? FToolsetJsonSchema(Parsed.ToSharedRef()) : FToolsetJsonSchema();
	}
}

bool FToolsetJsonSchemaProperty::operator==(const FToolsetJsonSchemaProperty& Other) const
{
	return UE::ToolsetRegistry::Private::AreJsonObjectsIdentical(
		Schema.GetJsonObject(), Other.Schema.GetJsonObject());
}

bool FToolsetJsonSchemaProperty::Serialize(FArchive& Ar)
{
	// The schema contains no UObject references.
	if (Ar.IsObjectReferenceCollector())
	{
		return true;
	}

	FString SchemaText;
	// Inspector archives also need the payload, even when they are not saving.
	if (!Ar.IsLoading())
	{
		SchemaText = Schema.ToJsonString();
	}

	Ar << SchemaText;

	// Errors belong on the archive; returning false would request fallback serialization.
	if (Ar.IsError())
	{
		return true;
	}

	if (Ar.IsLoading())
	{
		UE::ToolsetRegistry::FToolsetJsonSchema ParsedSchema =
			UE::ToolsetRegistry::Private::SchemaFromText(SchemaText);
		if (!SchemaText.IsEmpty() && ParsedSchema.IsEmpty())
		{
			Ar.SetError();
			UE_LOGF(LogToolsetRegistry, Warning,
				"Unable to deserialize toolset JSON schema from '%ls': invalid JSON.",
				*Ar.GetArchiveName());
			return true;
		}

		Schema = MoveTemp(ParsedSchema);
	}

	return true;
}

bool FToolsetJsonSchemaProperty::ExportTextItem(FString& ValueStr,
	const FToolsetJsonSchemaProperty&, UObject*, int32 PortFlags, UObject*) const
{
	const FString SchemaText = Schema.ToJsonString();

	// Append to preserve container prefixes; quote delimited JSON to hide its separators.
	ValueStr += (PortFlags & PPF_Delimited)
		? FString::Printf(TEXT("\"%s\""), *SchemaText.ReplaceCharWithEscapedChar())
		: SchemaText;

	return true;
}

bool FToolsetJsonSchemaProperty::ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, UObject*,
	FOutputDevice* ErrorText)
{
	// Native-import failure falls back to reflected parsing at the original cursor.
	const TCHAR* ParsedBuffer = Buffer;
	FString SchemaText;
	if (PortFlags & PPF_Delimited)
	{
		int32 NumCharsRead = 0;
		if (!FParse::QuotedString(ParsedBuffer, SchemaText, &NumCharsRead))
		{
			if (ErrorText)
			{
				ErrorText->Logf(ELogVerbosity::Warning,
					TEXT("FToolsetJsonSchemaProperty::ImportTextItem: expected a quoted schema: %s"),
					Buffer);
			}

			return false;
		}

		ParsedBuffer += NumCharsRead;
	}
	else
	{
		SchemaText = ParsedBuffer;
		ParsedBuffer += SchemaText.Len();
	}

	UE::ToolsetRegistry::FToolsetJsonSchema ParsedSchema =
		UE::ToolsetRegistry::Private::SchemaFromText(SchemaText);
	if (!SchemaText.IsEmpty() && ParsedSchema.IsEmpty())
	{
		if (ErrorText)
		{
			ErrorText->Logf(ELogVerbosity::Warning,
				TEXT("FToolsetJsonSchemaProperty::ImportTextItem: unable to parse json: %s"),
				*SchemaText);
		}

		return false;
	}

	Schema = MoveTemp(ParsedSchema);
	Buffer = ParsedBuffer;
	return true;
}
