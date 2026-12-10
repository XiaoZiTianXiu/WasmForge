// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"

class FProperty;
class FText;
class FVariant;
class UScriptStruct;

/**
 * FVariant as a plain JSON value, rather than its reflected type number and serialized bytes:
 * null, a boolean, a number, a string, an array of bytes, or for a core struct (e.g. IntPoint) an object whose
 * _structType names the struct, as for FInstancedStruct. Every value converts back.
 */
namespace UE::Json::Private
{
	JSONUTILITIES_API bool IsVariantStruct(const UScriptStruct* InStruct);

	/** @return True if InProperty is an FVariant property. */
	JSONUTILITIES_API bool IsVariantProperty(const FProperty* InProperty);

	/** @param InStructToJson Writes the fields of a core struct value held by the variant into the given object. */
	JSONUTILITIES_API TSharedPtr<FJsonValue> VariantToJsonValue(const FVariant& InVariant,
		TFunctionRef<bool(const UScriptStruct*, const void*, TSharedRef<FJsonObject>)> InStructToJson);

	/**
	 * @param InJsonToStruct Reads the fields of a JSON object into a core struct value.
	 * @return false, with a reason, for a JSON value that has no variant form.
	 */
	JSONUTILITIES_API bool JsonValueToVariant(const TSharedPtr<FJsonValue>& InJsonValue, const FProperty& InProperty, FVariant& OutVariant, FText* OutFailReason,
		TFunctionRef<bool(const TSharedRef<FJsonObject>&, const UScriptStruct*, void*)> InJsonToStruct);

	/** Fills the JSON schema of a variant property: any JSON value, with _structType for an object. */
	JSONUTILITIES_API void MakeVariantSchema(const TSharedRef<FJsonObject>& OutSchema);
}
