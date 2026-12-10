// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ToolsetRegistry/ToolsetJsonConverter.h"

namespace UE::ToolsetRegistry
{
	/**
	 * Converts FGuid to/from a JSON string in FGuid::EGuidFormats::DigitsWithHyphensLower form,
	 * lowercase as the UUID spec asks text to be written; the uppercase form is still read.
	 *
	 * Quality-of-life converter for agents. Without it, the default FJsonObjectConverter
	 * exposes FGuid as an object {a, b, c, d} of four uint32s — agents have to manually
	 * plumb the four parts around and sometimes echo them back to the user, which is
	 * unreadable. With the converter the schema is a single hex string in standard
	 * 8-4-4-4-12 form, so the reflected GUID is human-recognizable in transcripts.
	 * Structs derived from FGuid that add no members, such as typed ids, convert the same way.
	 */
	class FToolsetGuidConverter : public FToolsetJsonConverter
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
