// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ToolsetRegistry/ToolsetJsonConverter.h"

namespace UE::ToolsetRegistry
{
	/**
	 * Customizes enum properties' JSON schema and import/export so the schema advertises only
	 * settable values and import validates what the engine's default converter does not.
	 *
	 * Without this converter, an enum property's numeric import path writes the raw integer with
	 * no range check (only the name-string path validates) -- so an agent could pass e.g. 7 for a
	 * two-value enum and drive a tool's switch into an undefined case and crash the editor.
	 *
	 * This converter's import is both stricter and more permissive than that default: stricter
	 * because out-of-range numbers and undefined bits are rejected outright, and more permissive
	 * because a value may be given as a number, an identifier, an editor-facing DisplayName, or
	 * (for a bitmask enum) a combination of flags -- and whichever spelling is used, acceptance is
	 * decided by the resolved value, not by whether it matches the schema's advertised name. A
	 * bitmask enum's export is also fully replaced, composing "A | B" name text for any value.
	 */
	class FToolsetEnumConverter : public FToolsetJsonConverter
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
	};
}
