// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TransformConverter.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "JsonObjectConverter.h"
#include "Math/Transform.h"
#include "ToolsetRegistry/JsonConversion.h"

namespace UE::ToolsetRegistry
{
	namespace
	{
		const TCHAR* const TranslationKey = TEXT("translation");
		const TCHAR* const RotationKey = TEXT("rotation");
		const TCHAR* const ScaleKey = TEXT("scale3D");

		// Sets each axis default under FieldSchemas (translation/rotation/scale3D) to the matching axis of
		// DefaultJson, so the schema advertises the default the transform actually takes rather than
		// the generic per-axis 0 (wrong for scale).
		void SetAxisDefaults(const TSharedPtr<FJsonObject>& FieldSchemas, const TSharedPtr<FJsonObject>& DefaultJson)
		{
			for (const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>& Field : DefaultJson->Values)
			{
				const TSharedPtr<FJsonObject>* DefaultAxes = nullptr;
				const TSharedPtr<FJsonObject>* FieldSchema = nullptr;
				const TSharedPtr<FJsonObject>* AxisSchemas = nullptr;
				if (!Field.Value->TryGetObject(DefaultAxes) ||
					!FieldSchemas->TryGetObjectField(FString(Field.Key.ToView()), FieldSchema) ||
					!(*FieldSchema)->TryGetObjectField(TEXT("properties"), AxisSchemas))
				{
					continue;
				}
				for (const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>& Axis : (*DefaultAxes)->Values)
				{
					double Default = 0.0;
					const TSharedPtr<FJsonObject>* AxisSchema = nullptr;
					if (Axis.Value->TryGetNumber(Default) &&
						(*AxisSchemas)->TryGetObjectField(FString(Axis.Key.ToView()), AxisSchema))
					{
						// The identity rotation's roll comes back as -0; don't advertise that.
						(*AxisSchema)->SetNumberField(TEXT("default"), Default == 0.0 ? 0.0 : Default);
					}
				}
			}
		}
	}

	FString FToolsetTransformConverter::GetName() const
	{
		static FString Name(TEXT("TransformConverter"));
		return Name;
	}

	bool FToolsetTransformConverter::CanConvertProperty(TNotNull<const FProperty*> Property)
	{
		if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
		{
			if (StructProperty->Struct == TBaseStructure<FTransform>::Get())
			{
				return true;
			}
		}
		return false;
	}

	TSharedPtr<FJsonObject> FToolsetTransformConverter::PropertyToJsonSchema(
		TNotNull<const FProperty*> Property)
	{
		TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
		Schema->SetStringField(TEXT("type"), TEXT("object"));
		TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();
		Properties->SetObjectField(TranslationKey, VectorJsonSchema());
		Properties->SetObjectField(RotationKey, RotatorJsonSchema());
		Properties->SetObjectField(ScaleKey, VectorJsonSchema());
		SetAxisDefaults(Properties, PropertyToDefault(Property, FString())->AsObject());
		Schema->SetObjectField(TEXT("properties"), Properties);
		ApplyPropertyDescription(Schema, Property);
		return Schema;
	}

	TSharedPtr<FJsonValue> FToolsetTransformConverter::PropertyToDefault(
		TNotNull<const FProperty*> Property, const FString& DefaultString)
	{
		FTransform DefaultTransform = FTransform::Identity;
		if (!DefaultString.IsEmpty())
		{
			Property->ImportText_Direct(*DefaultString, &DefaultTransform, nullptr, PPF_None);
		}
		return MakeShared<FJsonValueObject>(BuildJsonObject(DefaultTransform));
	}

	TSharedPtr<FJsonValue> FToolsetTransformConverter::PropertyToJsonData(
		TNotNull<FProperty*> Property, const void* Value)
	{
		return MakeShared<FJsonValueObject>(BuildJsonObject(*static_cast<const FTransform*>(Value)));
	}

	FToolsetJsonImportResult FToolsetTransformConverter::JsonDataToProperty(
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
				TEXT("%s is not a JSON object for transform property '%s'"),
				*Internal::JsonToString(JsonValue.ToSharedRef()), *Property->GetName()));
		}

		// Parse into a copy so a rejected value leaves the property untouched.
		FTransform& OutTransform = *static_cast<FTransform*>(OutValue);
		FTransform Parsed = OutTransform;
		const FToolsetJsonImportResult Result = ParseJsonObject(*ParsedObject, Parsed, Context.OutDiagnostics, Context.ImportFlags);
		if (Result.Outcome == EToolsetJsonImportOutcome::Imported)
		{
			OutTransform = Parsed;
		}
		return Result;
	}

	TSharedPtr<FJsonObject> FToolsetTransformConverter::BuildJsonObject(const FTransform& Transform)
	{
		// Kept in engine (FRU) space until here; VectorToJson/RotatorToJson do the LUF conversion.
		TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
		JsonObject->SetField(TranslationKey, VectorToJson(Transform.GetTranslation()));
		JsonObject->SetField(RotationKey, RotatorToJson(Transform.GetRotation().Rotator()));
		JsonObject->SetField(ScaleKey, VectorToJson(Transform.GetScale3D(), /*bIsScale=*/true));
		return JsonObject;
	}

	FToolsetJsonImportResult FToolsetTransformConverter::ParseJsonObject(
		const TSharedPtr<FJsonObject>& JsonObject, FTransform& InOutTransform,
		TArray<FJsonImportDiagnostic>* OutDiagnostics, EJsonObjectImportFlags ImportFlags)
	{
		// ImportVectorField/ImportRotatorField do the LUF conversion when parsing and leave axes absent
		// from the JSON as they were passed in, so each is seeded from the transform's current value.
		if (const TSharedPtr<FJsonValue> TranslationValue = JsonObject->TryGetField(TranslationKey))
		{
			FVector Translation = InOutTransform.GetTranslation();
			const FToolsetJsonImportResult Result = ImportVectorField(
				TranslationKey, TranslationValue, Translation, /*bIsScale=*/false, OutDiagnostics, ImportFlags);
			if (Result.Outcome != EToolsetJsonImportOutcome::Imported)
			{
				return Result;
			}
			InOutTransform.SetTranslation(Translation);
		}
		if (const TSharedPtr<FJsonValue> RotationValue = JsonObject->TryGetField(RotationKey))
		{
			FRotator Rotation = InOutTransform.GetRotation().Rotator();
			const FToolsetJsonImportResult Result = ImportRotatorField(
				RotationKey, RotationValue, Rotation, OutDiagnostics, ImportFlags);
			if (Result.Outcome != EToolsetJsonImportOutcome::Imported)
			{
				return Result;
			}
			InOutTransform.SetRotation(Rotation.Quaternion());
		}
		if (const TSharedPtr<FJsonValue> ScaleValue = JsonObject->TryGetField(ScaleKey))
		{
			FVector Scale = InOutTransform.GetScale3D();
			const FToolsetJsonImportResult Result = ImportVectorField(
				ScaleKey, ScaleValue, Scale, /*bIsScale=*/true, OutDiagnostics, ImportFlags);
			if (Result.Outcome != EToolsetJsonImportOutcome::Imported)
			{
				return Result;
			}
			InOutTransform.SetScale3D(Scale);
		}

		// The fields above are pulled out by name rather than via generic struct reflection, so anything
		// else in the object was never checked against FTransform's members; surface it the same way
		// the reflection path would.
		if (OutDiagnostics)
		{
			for (const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>& Pair : JsonObject->Values)
			{
				const FString Key(Pair.Key.ToView());
				if (Key != TranslationKey && Key != RotationKey && Key != ScaleKey)
				{
					OutDiagnostics->Add(FJsonImportDiagnostic{
						EJsonImportDiagnosticKind::UnmatchedKey, Key, TBaseStructure<FTransform>::Get(),
						nullptr, Key, EJson::None });
				}
			}
		}

		return FToolsetJsonImportResult::Imported();
	}

	FToolsetJsonImportResult FToolsetTransformConverter::ImportVectorField(
		const TCHAR* Field, const TSharedPtr<FJsonValue>& FieldValue, FVector& InOutValue, bool bIsScale,
		TArray<FJsonImportDiagnostic>* OutDiagnostics, EJsonObjectImportFlags ImportFlags)
	{
		const TSharedPtr<FJsonObject>* FieldObject = nullptr;
		if (!FieldValue->TryGetObject(FieldObject) || !FieldObject || !FieldObject->IsValid())
		{
			return FToolsetJsonImportResult::Rejected(FString::Printf(
				TEXT("The transform's '%s' is not a JSON object"), Field));
		}
		const FToolsetJsonImportResult Result = ImportLeftUpForwardVector(*FieldObject, InOutValue, bIsScale, OutDiagnostics, ImportFlags);
		if (Result.Outcome != EToolsetJsonImportOutcome::Unhandled)
		{
			return Result;
		}
		return ImportStructField(Field, *FieldObject, TBaseStructure<FVector>::Get(), &InOutValue, OutDiagnostics, ImportFlags);
	}

	FToolsetJsonImportResult FToolsetTransformConverter::ImportRotatorField(
		const TCHAR* Field, const TSharedPtr<FJsonValue>& FieldValue, FRotator& InOutValue,
		TArray<FJsonImportDiagnostic>* OutDiagnostics, EJsonObjectImportFlags ImportFlags)
	{
		const TSharedPtr<FJsonObject>* FieldObject = nullptr;
		if (!FieldValue->TryGetObject(FieldObject) || !FieldObject || !FieldObject->IsValid())
		{
			return FToolsetJsonImportResult::Rejected(FString::Printf(
				TEXT("The transform's '%s' is not a JSON object"), Field));
		}
		const FToolsetJsonImportResult Result = ImportLeftUpForwardRotator(*FieldObject, InOutValue, OutDiagnostics, ImportFlags);
		if (Result.Outcome != EToolsetJsonImportOutcome::Unhandled)
		{
			return Result;
		}
		return ImportStructField(Field, *FieldObject, TBaseStructure<FRotator>::Get(), &InOutValue, OutDiagnostics, ImportFlags);
	}

	FToolsetJsonImportResult FToolsetTransformConverter::ImportStructField(
		const TCHAR* Field, const TSharedPtr<FJsonObject>& FieldObject, const UScriptStruct* Struct, void* OutValue,
		TArray<FJsonImportDiagnostic>* OutDiagnostics, EJsonObjectImportFlags ImportFlags)
	{
		FText FailReason;
		if (ToolsetJsonDataToStruct(FieldObject.ToSharedRef(), Struct, OutValue, OutDiagnostics, nullptr, ImportFlags, &FailReason))
		{
			return FToolsetJsonImportResult::Imported();
		}
		return FToolsetJsonImportResult::Rejected(FailReason.IsEmpty()
			? FString::Printf(TEXT("The transform's '%s' could not be imported"), Field)
			: FString::Printf(TEXT("The transform's '%s': %s"), Field, *FailReason.ToString()));
	}
}
