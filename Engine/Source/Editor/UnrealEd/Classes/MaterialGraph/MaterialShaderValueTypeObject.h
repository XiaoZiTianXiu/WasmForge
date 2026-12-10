// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Shader/ShaderTypes.h"
#include "MaterialShaderValueTypeObject.generated.h"

/**
 * Lightweight flyweight UObject that wraps a UE::Shader::EValueType.
 * One singleton instance per EValueType value, stored in PinType.PinSubCategoryObject
 * to carry shader value type information without modifying PinCategory or PinSubCategory.
 * Used by the new material translator to drive pin and wire coloring.
 *
 * Owned by UMaterialShaderValueTypeSubsystem, whose lifetime is tied to GEditor.
 */
UCLASS(MinimalAPI, Transient)
class UMaterialShaderValueTypeObject : public UObject
{
	GENERATED_BODY()

public:
	UE::Shader::EValueType ValueType = UE::Shader::EValueType::Void;

	/**
	 * Whether the producing MIR value was resolved to half precision by the new translator's precision analysis. Stamped onto pins by
	 * UMaterialGraph::UpdatePinTypes and read by the schema/drawing policy to pick a distinct wire color.  Always false for the legacy path.
	 */
	bool bIsHalf = false;

	/** Get or create the flyweight singleton for a given (EValueType, bIsHalf) pair. Returns nullptr for EValueType::Void or if GEditor is not available. */
	UNREALED_API static UMaterialShaderValueTypeObject* Get(UE::Shader::EValueType InType, bool bInIsHalf = false);
};
