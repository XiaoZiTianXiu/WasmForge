// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "JsonObjectConverter.h"
#include "Templates/SharedPointer.h"

class FJsonObject;
class FJsonValue;


/// Contains ToolsetRegistry specific wrappers for JSON schema and data generation.
/// These wrappers perform custom transformations on specific property types, like
/// converting UObject* and UClass* to FToolsetReference (vs the default in
/// JsonUtilities which is a string).
namespace UE::ToolsetRegistry::Internal::ToolsetJson
{
	/*
	 * Converts an FProperty to JSON schema.
	 * @param Property The FProperty to convert.
	 * @return JSON schema that represents the FProperty.
	 */
	TOOLSETREGISTRY_API TSharedPtr<FJsonObject> PropertyToJsonSchema(TNotNull<const FProperty*> Property);
	/*
	 * Gets an FProperty on an instance to JSON data.
	 * @param Property The FProperty to convert.
	 * @param Value The object or struct to get the value from.
	 * @param Schema If non-null, the value's schema; object keys take the casing it declares.
	 * @return JSON data that represents the value of the FProperty.
	 */
	TOOLSETREGISTRY_API TSharedPtr<FJsonValue> PropertyToJsonData(
		TNotNull<FProperty*> Property, TNotNull<const void*> Value, const TSharedPtr<FJsonObject>& Schema = nullptr);
	/*
	 * Set an FProperty on an instance from JSON data.
	 * @param JsonValue The JSON data to convert.
	 * @param Property The FProperty to apply the data to.
	 * @param OutValue The object or struct to modify.
	 * @param OutDiagnostics If non-null, collects import diagnostics (unmatched keys, type mismatches).
	 * @param ImportFlags Import options, e.g. StrictForImmutableStructs to reject a partial FVector, FQuat, ... for a fresh value.
	 * @param OutFailReason If non-null, receives why the import failed. If null, a converter's rejection is raised as a
	 *        script error instead.
	 * @return True if the data was converted successfully.
	 */
	TOOLSETREGISTRY_API bool JsonDataToProperty(
		const TSharedPtr<FJsonValue>& JsonValue, TNotNull<FProperty*> Property, TNotNull<void*> OutValue,
		UObject* Outer = nullptr, TArray<FJsonImportDiagnostic>* OutDiagnostics = nullptr,
		EJsonObjectImportFlags ImportFlags = EJsonObjectImportFlags::None, FText* OutFailReason = nullptr);

	// Returns true if the ToolsetJson converter registry would handle this property,
	// meaning callers must not bypass it by recursing field-by-field.
	TOOLSETREGISTRY_API bool HasCustomImporter(TNotNull<const FProperty*> Property);

	/*
	 * Converts a UStruct to JSON schema.
	 * @param StructDefinition The UStruct type to convert.
	 * @param UserVisiblePropertiesOnly Whether to export all properties or only the ones that appear in editor.
	 * @param InSkipAuthoredNames Authored property names to omit from the schema, if non-empty.
	 * @return JSON schema that represents the UStruct.
	 */
	TOOLSETREGISTRY_API TSharedPtr<FJsonObject> StructToJsonSchema(
		TNotNull<const UStruct*> StructDefinition, bool UserVisiblePropertiesOnly = false,
		const TSet<FString>& InSkipAuthoredNames = {});
	/*
	 * The property flags a conversion requires a property to carry, given the visibility mode. Shared
	 * so a caller deciding what to include by itself, rather than through a conversion, applies the
	 * same rule and cannot drift from it.
	 * @param UserVisiblePropertiesOnly Whether to require the flags that make a property appear in editor.
	 * @return The flags to test, or CPF_None when every property qualifies.
	 */
	TOOLSETREGISTRY_API EPropertyFlags GetCheckFlags(bool UserVisiblePropertiesOnly);
	/*
	 * Converts a UStruct instance to JSON data.
	 * @param StructDefinition The UStruct type to convert.
	 * @param Struct The UStruct instance to convert.
	 * @param UserVisiblePropertiesOnly Whether to export all properties or only the ones that appear in editor.
	 * @return JSON data that represents the UStruct instance.
	 */
	TSharedPtr<FJsonObject> StructToJsonData(
		TNotNull<const UStruct*> StructDefinition, TNotNull<const void*> Struct,
		bool UserVisiblePropertiesOnly = false);
	/*
	 * Updates a UStruct instance from JSON data.
	 * @param JsonObject The JSON data to convert.
	 * @param StructDefinition The UStruct type.
	 * @param OutStruct The UStruct instance to modify.
	 * @param OutDiagnostics If non-null, collects import diagnostics (unmatched keys, type mismatches).
	 * @param Outer Threaded into nested converters' FToolsetJsonImportContext::Outer.
	 * @param ImportFlags Import options, e.g. StrictForImmutableStructs to reject a partial FVector, FQuat, ... for a fresh value.
	 * @param OutFailReason If non-null, receives why the import failed. If null, a converter's rejection is raised as a
	 *        script error instead.
	 * @return True if the data was applied successfully.
	 */
	bool JsonDataToStruct(
		const TSharedRef<FJsonObject>& JsonObject, TNotNull<const UStruct*> StructDefinition,
		TNotNull<void*> OutStruct, TArray<FJsonImportDiagnostic>* OutDiagnostics = nullptr,
		UObject* Outer = nullptr,
		EJsonObjectImportFlags ImportFlags = EJsonObjectImportFlags::None, FText* OutFailReason = nullptr);
}  // namespace UE::ToolsetRegistry::Internal::ToolsetJson
