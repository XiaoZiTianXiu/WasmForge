// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ToolsetRegistry/ToolsetJsonConverter.h"

namespace UE::WorldConditionsToolset
{
	/**
	 * JSON converter for FWorldConditionQueryDefinition.
	 * Serializes the query's UPROPERTYs via the ToolsetJson pipeline,
	 * plus a description convenience field.
	 * On deserialization, rebuilds the SharedDefinition via Initialize().
	 */
	class FWorldConditionQueryConverter : public UE::ToolsetRegistry::FToolsetJsonConverter
	{
	public:
		virtual FString GetName() const override;
		virtual bool CanConvertProperty(TNotNull<const FProperty*> Property) override;
		virtual TSharedPtr<FJsonObject> PropertyToJsonSchema(TNotNull<const FProperty*> Property) override;
		virtual TSharedPtr<FJsonValue> PropertyToDefault(TNotNull<const FProperty*> Property, const FString& DefaultString) override;
		virtual TSharedPtr<FJsonValue> PropertyToJsonData(TNotNull<FProperty*> Property, const void* Value) override;
		virtual UE::ToolsetRegistry::FToolsetJsonImportResult JsonDataToProperty(const TSharedPtr<FJsonValue>& JsonValue, TNotNull<FProperty*> Property, void* OutValue, const UE::ToolsetRegistry::FToolsetJsonImportContext& Context) override;
	};
}
