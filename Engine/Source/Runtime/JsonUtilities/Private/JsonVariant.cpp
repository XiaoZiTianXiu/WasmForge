// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "JsonVariant.h"

#include "Internationalization/Text.h"
#include "JsonGlobals.h"
#include "Misc/Variant.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Class.h"
#include "UObject/StructOnScope.h"
#include "UObject/TopLevelAssetPath.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"
#include "UObject/VariantStruct.h"

#define LOCTEXT_NAMESPACE "JsonObjectConverter"

namespace UE::Json::Private
{
	namespace
	{
		const TCHAR* const VariantStructTypeField = TEXT("_structType");

		/** @return The name of InType for error messages, e.g. Enum, or Custom+1 for a type registered outside Core */
		FString GetVariantTypeName(EVariantTypes InType)
		{
			const int64 TypeValue = static_cast<int64>(InType);
			static const UEnum* VariantTypesEnum = FindObject<UEnum>(FTopLevelAssetPath(TEXT("/Script/CoreUObject"), TEXT("EVariantTypes")));
			// The reflected enum's generated _MAX entry is Custom+1, a custom type
			if (VariantTypesEnum && TypeValue <= static_cast<int64>(EVariantTypes::Custom) && VariantTypesEnum->IsValidEnumValue(TypeValue))
			{
				return VariantTypesEnum->GetNameStringByValue(TypeValue);
			}
			return FString::Printf(TEXT("Custom+%lld"), TypeValue - static_cast<int64>(EVariantTypes::Custom));
		}

		TSharedPtr<FJsonValue> MakeVariantIntegerJson(int64 Value)
		{
			// A number string keeps 64-bit values exact; a double would round them above 2^53.
			return MakeShared<FJsonValueNumberString>(LexToString(Value));
		}

		FString VariantJsonToText(const TSharedPtr<FJsonValue>& InJsonValue)
		{
			FString Out;
			const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
			FJsonSerializer::Serialize(InJsonValue, FString(), Writer);
			return Out;
		}

		bool FailVariantImport(const TSharedPtr<FJsonValue>& InJsonValue, const FProperty& InProperty, const FText& InWhy, FText* OutFailReason)
		{
			const FString JsonText = VariantJsonToText(InJsonValue);
			UE_LOGF(LogJson, Error, "JsonValueToUProperty - Unable to import %ls into FVariant property %ls: %ls",
				*JsonText, *InProperty.GetAuthoredName(), *InWhy.ToString());
			if (OutFailReason)
			{
				*OutFailReason = FText::Format(LOCTEXT("FailImportVariant", "Unable to import {0} into FVariant property {1}: {2}"),
					FText::FromString(JsonText), FText::FromString(InProperty.GetAuthoredName()), InWhy);
			}
			return false;
		}

		bool JsonArrayToVariant(const TSharedPtr<FJsonValue>& InJsonValue, const FProperty& InProperty, FVariant& OutVariant, FText* OutFailReason)
		{
			TArray<uint8> Bytes;
			for (const TSharedPtr<FJsonValue>& Item : InJsonValue->AsArray())
			{
				int64 Byte = 0;
				if (!Item.IsValid() || Item->Type != EJson::Number || !Item->TryGetNumber(Byte) || static_cast<double>(Byte) != Item->AsNumber()
					|| Byte < 0 || Byte > MAX_uint8)
				{
					return FailVariantImport(InJsonValue, InProperty, LOCTEXT("VariantArrayNotBytes", "an array is a byte array, so takes integers from 0 to 255 only"), OutFailReason);
				}
				Bytes.Add(static_cast<uint8>(Byte));
			}
			OutVariant = MoveTemp(Bytes);
			return true;
		}

		bool JsonObjectToVariant(const TSharedPtr<FJsonValue>& InJsonValue, const FProperty& InProperty, FVariant& OutVariant, FText* OutFailReason,
			TFunctionRef<bool(const TSharedRef<FJsonObject>&, const UScriptStruct*, void*)> InJsonToStruct)
		{
			const TSharedRef<FJsonObject> Object = InJsonValue->AsObject().ToSharedRef();
			FString StructTypePath;
			if (!Object->TryGetStringField(VariantStructTypeField, StructTypePath))
			{
				return FailVariantImport(InJsonValue, InProperty, LOCTEXT("VariantObjectNoType", "an object needs _structType, the path of a core struct such as /Script/CoreUObject.IntPoint"), OutFailReason);
			}

			const UScriptStruct* Struct = FindObject<UScriptStruct>(nullptr, *StructTypePath);
			if (!Struct || UE::Variant::GetTypeForStruct(Struct) == EVariantTypes::Empty)
			{
				return FailVariantImport(InJsonValue, InProperty, FText::Format(LOCTEXT("VariantObjectBadType", "_structType '{0}' is not a struct a variant can hold"), FText::FromString(StructTypePath)), OutFailReason);
			}

			FStructOnScope StructValue(Struct);
			if (!InJsonToStruct(Object, Struct, StructValue.GetStructMemory()))
			{
				return FailVariantImport(InJsonValue, InProperty, FText::Format(LOCTEXT("VariantObjectFields", "its fields do not import into {0}"), FText::FromString(StructTypePath)), OutFailReason);
			}
			UE::Variant::SetStructValue(OutVariant, Struct, StructValue.GetStructMemory());
			return true;
		}
	}

	bool IsVariantStruct(const UScriptStruct* InStruct)
	{
		return InStruct && InStruct == TBaseStructure<FVariant>::Get();
	}

	bool IsVariantProperty(const FProperty* InProperty)
	{
		const FStructProperty* StructProperty = CastField<FStructProperty>(InProperty);
		return StructProperty && IsVariantStruct(StructProperty->Struct);
	}

	TSharedPtr<FJsonValue> VariantToJsonValue(const FVariant& InVariant,
		TFunctionRef<bool(const UScriptStruct*, const void*, TSharedRef<FJsonObject>)> InStructToJson)
	{
		switch (InVariant.GetType())
		{
		case EVariantTypes::Empty:
			return MakeShared<FJsonValueNull>();
		case EVariantTypes::Bool:
			return MakeShared<FJsonValueBoolean>(InVariant.GetValue<bool>());
		case EVariantTypes::Int8:
			return MakeVariantIntegerJson(InVariant.GetValue<int8>());
		case EVariantTypes::Int16:
			return MakeVariantIntegerJson(InVariant.GetValue<int16>());
		case EVariantTypes::Int32:
			return MakeVariantIntegerJson(InVariant.GetValue<int32>());
		case EVariantTypes::Int64:
			return MakeVariantIntegerJson(InVariant.GetValue<int64>());
		case EVariantTypes::UInt8:
			return MakeVariantIntegerJson(InVariant.GetValue<uint8>());
		case EVariantTypes::UInt16:
			return MakeVariantIntegerJson(InVariant.GetValue<uint16>());
		case EVariantTypes::UInt32:
			return MakeVariantIntegerJson(InVariant.GetValue<uint32>());
		case EVariantTypes::UInt64:
			return MakeShared<FJsonValueNumberString>(LexToString(InVariant.GetValue<uint64>()));
		case EVariantTypes::Float:
			return MakeShared<FJsonValueNumber>(InVariant.GetValue<float>());
		case EVariantTypes::Double:
			return MakeShared<FJsonValueNumber>(InVariant.GetValue<double>());
		case EVariantTypes::String:
			return MakeShared<FJsonValueString>(InVariant.GetValue<FString>());
		case EVariantTypes::Name:
			return MakeShared<FJsonValueString>(InVariant.GetValue<FName>().ToString());
		case EVariantTypes::Ansichar:
			{
				const ANSICHAR Char = InVariant.GetValue<ANSICHAR>();
				return MakeShared<FJsonValueString>(FString::ConstructFromPtrSize(&Char, 1));
			}
		case EVariantTypes::Widechar:
			{
				const WIDECHAR Char = InVariant.GetValue<WIDECHAR>();
				return MakeShared<FJsonValueString>(FString::ConstructFromPtrSize(&Char, 1));
			}
		case EVariantTypes::ByteArray:
			{
				TArray<TSharedPtr<FJsonValue>> Bytes;
				for (const uint8 Byte : InVariant.GetValue<TArray<uint8>>())
				{
					Bytes.Add(MakeVariantIntegerJson(Byte));
				}
				return MakeShared<FJsonValueArray>(MoveTemp(Bytes));
			}
		default:
			break;
		}

		if (const UScriptStruct* Struct = UE::Variant::GetStructForType(InVariant.GetType()))
		{
			FStructOnScope StructValue(Struct);
			UE::Variant::GetStructValue(InVariant, StructValue.GetStructMemory());
			TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
			Object->SetStringField(VariantStructTypeField, Struct->GetPathName());
			if (InStructToJson(Struct, StructValue.GetStructMemory(), Object))
			{
				return MakeShared<FJsonValueObject>(Object);
			}
			return TSharedPtr<FJsonValue>();
		}

		UE_LOGF(LogJson, Error, "UPropertyToJsonValue - FVariant holds a value of type %ls, which has no JSON form: Enum, NetworkGUID and custom variant types are not supported",
			*GetVariantTypeName(InVariant.GetType()));
		return TSharedPtr<FJsonValue>();
	}

	bool JsonValueToVariant(const TSharedPtr<FJsonValue>& InJsonValue, const FProperty& InProperty, FVariant& OutVariant, FText* OutFailReason,
		TFunctionRef<bool(const TSharedRef<FJsonObject>&, const UScriptStruct*, void*)> InJsonToStruct)
	{
		if (!InJsonValue.IsValid() || InJsonValue->Type == EJson::Null)
		{
			OutVariant.Empty();
			return true;
		}

		// Values are assigned as new FVariants: assigning in place keeps the old serialized bytes past the new value's end.
		switch (InJsonValue->Type)
		{
		case EJson::Boolean:
			OutVariant = FVariant(InJsonValue->AsBool());
			return true;
		case EJson::String:
			OutVariant = FVariant(InJsonValue->AsString());
			return true;
		case EJson::Number:
			{
				// An integer is stored as Int64 (UInt64 above its range), any other number as Double.
				// A number that kept its text is read from the text, which keeps 64-bit values exact: only integer
				// notation is an integer, so 1000.0 or 1e3 stays a Double. The integer parsers saturate on overflow,
				// so a parse only counts if it converts back to the same text.
				FString Text;
				if (InJsonValue->PreferStringRepresentation() && InJsonValue->TryGetString(Text))
				{
					int64 ParsedInteger = 0;
					uint64 ParsedUnsigned = 0;
					if (LexTryParseString(ParsedInteger, *Text) && LexToString(ParsedInteger) == Text)
					{
						OutVariant = FVariant(ParsedInteger);
					}
					else if (LexTryParseString(ParsedUnsigned, *Text) && LexToString(ParsedUnsigned) == Text)
					{
						OutVariant = FVariant(ParsedUnsigned);
					}
					else
					{
						OutVariant = FVariant(InJsonValue->AsNumber());
					}
					return true;
				}

				int64 IntegerValue = 0;
				uint64 UnsignedValue = 0;
				const double NumberValue = InJsonValue->AsNumber();
				if (InJsonValue->TryGetNumber(IntegerValue) && static_cast<double>(IntegerValue) == NumberValue)
				{
					OutVariant = FVariant(IntegerValue);
				}
				else if (InJsonValue->TryGetNumber(UnsignedValue) && static_cast<double>(UnsignedValue) == NumberValue)
				{
					OutVariant = FVariant(UnsignedValue);
				}
				else
				{
					OutVariant = FVariant(NumberValue);
				}
				return true;
			}
		case EJson::Array:
			return JsonArrayToVariant(InJsonValue, InProperty, OutVariant, OutFailReason);
		case EJson::Object:
			return JsonObjectToVariant(InJsonValue, InProperty, OutVariant, OutFailReason, InJsonToStruct);
		default:
			return FailVariantImport(InJsonValue, InProperty, LOCTEXT("VariantUnknownJson", "the JSON value has no variant form"), OutFailReason);
		}
	}

	void MakeVariantSchema(const TSharedRef<FJsonObject>& OutSchema)
	{
		TArray<TSharedPtr<FJsonValue>> Types;
		for (const TCHAR* Type : { TEXT("null"), TEXT("boolean"), TEXT("integer"), TEXT("number"), TEXT("string"), TEXT("array"), TEXT("object") })
		{
			Types.Add(MakeShared<FJsonValueString>(Type));
		}
		OutSchema->SetArrayField(TEXT("type"), Types);

		// The instructions belong on _structType and on the items, not on the variant itself: this schema sits in a
		// property's slot, and a description here would shadow what that property documents about itself.
		TSharedRef<FJsonObject> StructTypeSchema = MakeShared<FJsonObject>();
		StructTypeSchema->SetStringField(TEXT("type"), TEXT("string"));
		StructTypeSchema->SetStringField(TEXT("description"), TEXT("For an object: the path of the core struct it holds."));
		TArray<TSharedPtr<FJsonValue>> StructPaths;
		for (int32 Type = 0; Type < static_cast<int32>(EVariantTypes::Custom); ++Type)
		{
			if (const UScriptStruct* Struct = UE::Variant::GetStructForType(static_cast<EVariantTypes>(Type)))
			{
				StructPaths.Add(MakeShared<FJsonValueString>(Struct->GetPathName()));
			}
		}
		StructTypeSchema->SetArrayField(TEXT("enum"), StructPaths);
		TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
		Properties->SetObjectField(VariantStructTypeField, StructTypeSchema);
		OutSchema->SetObjectField(TEXT("properties"), Properties);
		OutSchema->SetArrayField(TEXT("required"), { MakeShared<FJsonValueString>(VariantStructTypeField) });

		TSharedRef<FJsonObject> ByteSchema = MakeShared<FJsonObject>();
		ByteSchema->SetStringField(TEXT("type"), TEXT("integer"));
		ByteSchema->SetNumberField(TEXT("minimum"), 0);
		ByteSchema->SetNumberField(TEXT("maximum"), MAX_uint8);
		OutSchema->SetObjectField(TEXT("items"), ByteSchema);
	}
}

#undef LOCTEXT_NAMESPACE
