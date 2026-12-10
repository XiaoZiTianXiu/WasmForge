// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ToolsetRegistry/SpatialConverter.h"

namespace UE::ToolsetRegistry
{
	/// Converts FTransform properties to/from JSON using FTransform's own member names (translation,
	/// rotation, scale3D), except that rotation is a rotator rather than a quaternion. All three
	/// members go through the spatial converters, so they follow the display axis convention
	/// (x/y/z or left/up/forward). A field omitted from the JSON keeps its existing value.
	class FToolsetTransformConverter : public FSpatialConverter
	{
	public:
		virtual FString GetName() const override;

		virtual bool CanConvertProperty(TNotNull<const FProperty*> Property) override;

		virtual TSharedPtr<FJsonObject> PropertyToJsonSchema(
			TNotNull<const FProperty*> Property) override;

		virtual TSharedPtr<FJsonValue> PropertyToDefault(
			TNotNull<const FProperty*> Property, const FString& DefaultString) override;

		virtual TSharedPtr<FJsonValue> PropertyToJsonData(
			TNotNull<FProperty*> Property, const void* Value) override;

		virtual FToolsetJsonImportResult JsonDataToProperty(
			const TSharedPtr<FJsonValue>& JsonValue, TNotNull<FProperty*> Property,
			void* OutValue, const FToolsetJsonImportContext& Context) override;

	private:
		// Builds the JSON for Transform, always with all three fields.
		static TSharedPtr<FJsonObject> BuildJsonObject(const FTransform& Transform);

		// Applies the fields present in JsonObject onto InOutTransform, leaving the others as they are.
		// Each vector/rotator is seeded from the transform's current value before parsing, so axes
		// omitted from a partial field keep that value. Never Unhandled: a field that fails to import
		// rejects the whole transform with its reason.
		static FToolsetJsonImportResult ParseJsonObject(
			const TSharedPtr<FJsonObject>& JsonObject, FTransform& InOutTransform,
			TArray<FJsonImportDiagnostic>* OutDiagnostics, EJsonObjectImportFlags ImportFlags);

		// Imports one translation/rotation/scale3D field into InOutValue: the {left, up, forward} form
		// when the field uses it, otherwise the generic struct import. Field names the field in a
		// rejection's reason.
		static FToolsetJsonImportResult ImportVectorField(
			const TCHAR* Field, const TSharedPtr<FJsonValue>& FieldValue, FVector& InOutValue, bool bIsScale,
			TArray<FJsonImportDiagnostic>* OutDiagnostics, EJsonObjectImportFlags ImportFlags);
		static FToolsetJsonImportResult ImportRotatorField(
			const TCHAR* Field, const TSharedPtr<FJsonValue>& FieldValue, FRotator& InOutValue,
			TArray<FJsonImportDiagnostic>* OutDiagnostics, EJsonObjectImportFlags ImportFlags);

		// The generic struct import behind ImportVectorField and ImportRotatorField, for a field that
		// doesn't use the {left, up, forward} form.
		static FToolsetJsonImportResult ImportStructField(
			const TCHAR* Field, const TSharedPtr<FJsonObject>& FieldObject, const UScriptStruct* Struct, void* OutValue,
			TArray<FJsonImportDiagnostic>* OutDiagnostics, EJsonObjectImportFlags ImportFlags);
	};
}
