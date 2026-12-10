// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VectorConverter.h"

#include "Dom/JsonValue.h"
#include "JsonObjectConverter.h"
#include "Math/Vector.h"
#include "Misc/DefaultValueHelper.h"
#include "ToolsetRegistry/JsonConversion.h"
#include "UObject/UnrealType.h"

namespace
{
	// Same metadata key Blueprint graph pins key their own LUF-vector display off of (see
	// GraphEditorSpatialMetadataKey in SGraphPinVector.h).
	const FName SpatialMetadataKey(TEXT("Spatial"));

	// For a standalone FVector that represents a scale/size/extent rather than a position or
	// direction: relabels the same as meta=(Spatial) in LUF mode, but is never negated, matching how
	// FToolsetTransformConverter handles FTransform::Scale (see SpatialConverter.h's bIsScale).
	const FName SpatialScaleMetadataKey(TEXT("SpatialScale"));

	bool IsVectorProperty(TNotNull<const FProperty*> Property)
	{
		const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
		return StructProperty && StructProperty->Struct == TBaseStructure<FVector>::Get();
	}

	// Returns whether FToolsetVectorConverter should claim this property, and if so, whether it's a
	// scale (never negated) rather than a position or direction (negated in LUF mode).
	bool TryGetIsScale(TNotNull<const FProperty*> Property, bool& bOutIsScale)
	{
		if (!IsVectorProperty(Property))
		{
			return false;
		}
#if WITH_METADATA
		if (Property->HasMetaData(SpatialScaleMetadataKey))
		{
			bOutIsScale = true;
			return true;
		}
		if (Property->HasMetaData(SpatialMetadataKey))
		{
			bOutIsScale = false;
			return true;
		}
#endif
		// A bare FVector directly on a UFunction (a parameter or the return value, not a struct
		// member reached through one) is, by convention in this codebase's toolsets, always a
		// position or direction rather than a scale/size/extent -- so it's safe to treat as spatial
		// unconditionally, without requiring every toolset author to remember the tag.
		if (Property->GetOwner<UFunction>() != nullptr)
		{
			bOutIsScale = false;
			return true;
		}
		return false;
	}
}

namespace UE::ToolsetRegistry
{
	FString FToolsetVectorConverter::GetName() const
	{
		static FString Name(TEXT("VectorConverter"));
		return Name;
	}

	bool FToolsetVectorConverter::CanConvertProperty(TNotNull<const FProperty*> Property)
	{
		bool bIsScale = false;
		return TryGetIsScale(Property, bIsScale);
	}

	TSharedPtr<FJsonObject> FToolsetVectorConverter::PropertyToJsonSchema(
		TNotNull<const FProperty*> Property)
	{
		return VectorJsonSchema(Property);
	}

	TSharedPtr<FJsonValue> FToolsetVectorConverter::PropertyToDefault(
		TNotNull<const FProperty*> Property, const FString& DefaultString)
	{
		FVector DefaultVector = FVector::ZeroVector;
		// UHT records a C++ default as "X,Y,Z", which ImportText rejects
		if (!DefaultString.IsEmpty() && !FDefaultValueHelper::ParseVector(DefaultString, DefaultVector))
		{
			Property->ImportText_Direct(*DefaultString, &DefaultVector, nullptr, PPF_None);
		}
		bool bIsScale = false;
		TryGetIsScale(Property, bIsScale);
		return VectorToJson(DefaultVector, bIsScale);
	}

	TSharedPtr<FJsonValue> FToolsetVectorConverter::PropertyToJsonData(
		TNotNull<FProperty*> Property, const void* Value)
	{
		bool bIsScale = false;
		TryGetIsScale(Property, bIsScale);
		return VectorToJson(*static_cast<const FVector*>(Value), bIsScale);
	}

	FToolsetJsonImportResult FToolsetVectorConverter::JsonDataToProperty(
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
				TEXT("%s is not a JSON object for vector property '%s'"),
				*Internal::JsonToString(JsonValue.ToSharedRef()), *Property->GetName()));
		}

		// A vector in any other shape, such as {x, y, z}, is the default struct import's to read.
		bool bIsScale = false;
		TryGetIsScale(Property, bIsScale);
		return ImportLeftUpForwardVector(
			*ParsedObject, *static_cast<FVector*>(OutValue), bIsScale, Context.OutDiagnostics, Context.ImportFlags);
	}
}
