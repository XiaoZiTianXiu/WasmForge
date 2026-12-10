// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Dom/JsonObject.h"
#include "Templates/SharedPointer.h"

namespace UE::ToolsetRegistry::Internal
{
	// Convert a JSON string to a JSON object or return a null pointer if the string cannot be
	// parsed or isn't an object.
	TOOLSETREGISTRY_API TSharedPtr<FJsonObject> JsonStringToJsonObject(const FString& JsonString);

	// Return either the provided JSON object or return an empty object.
	TSharedRef<FJsonObject> JsonObjectOrEmpty(TSharedPtr<FJsonObject> JsonObject);

	// Convert a JSON string to a JSON value or return a null pointer if the string cannot be
	// parsed.
	TSharedPtr<FJsonValue> JsonStringToJsonValue(const FString& JsonString);

	// Convert a JSON object to a string.
	TOOLSETREGISTRY_API FString JsonToString(const TSharedRef<FJsonObject> JsonObject);

	// Convert a JSON value to a string.
	TOOLSETREGISTRY_API FString JsonToString(const TSharedRef<FJsonValue> JsonValue);

	// Converts keys found in schema to their original case. Keys not found in schema are kept as they are
	TSharedPtr<FJsonValue> RestoreSchemaKeyCase(const TSharedPtr<FJsonValue>& Value, const TSharedPtr<FJsonObject>& Schema);
}