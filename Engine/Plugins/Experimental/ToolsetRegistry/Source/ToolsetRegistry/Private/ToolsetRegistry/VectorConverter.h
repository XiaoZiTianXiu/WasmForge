// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ToolsetRegistry/SpatialConverter.h"

namespace UE::ToolsetRegistry
{
	/**
	 * Converts FVector properties between engine (FRU) space and the editor's active axis display
	 * coordinate system, for FVectors known to represent a position, direction, scale, or size.
	 * Passthrough for everything else, since an arbitrary FVector's semantics aren't safe to assume.
	 * A position/direction (meta=(Spatial), or a bare UFunction parameter/return) is negated in LUF
	 * mode; a scale/size (meta=(SpatialScale)) relabels the same way but is never negated.
	 *
	 * FVector properties inside an FTransform (see TransformConverter.h) are handled separately by
	 * FToolsetTransformConverter, which knows whether a given field is a translation or a scale; this
	 * converter is only for standalone FVector properties.
	 */
	class FToolsetVectorConverter : public FSpatialConverter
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
