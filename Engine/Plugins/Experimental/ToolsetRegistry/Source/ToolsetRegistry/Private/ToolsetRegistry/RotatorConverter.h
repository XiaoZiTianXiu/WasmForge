// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ToolsetRegistry/SpatialConverter.h"

namespace UE::ToolsetRegistry
{
	/**
	 * Converts FRotator properties between engine (FRU) space and the editor's active axis display
	 * coordinate system. Unlike FToolsetVectorConverter, this applies to every FRotator property
	 * unconditionally: rotation doesn't have the position-vs-scale ambiguity that makes untagged
	 * FVectors unsafe to convert, and the engine's own LUF rotation widgets (Details panel, Blueprint
	 * graph pins) likewise don't gate on a metadata tag.
	 */
	class FToolsetRotatorConverter : public FSpatialConverter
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
