// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"
#include "Shader/ShaderTypes.h"
#include "MaterialShaderValueTypeSubsystem.generated.h"

class UMaterialShaderValueTypeObject;

/**
 * Editor subsystem that owns the flyweight UMaterialShaderValueTypeObject instances.
 * Lifetime tied to GEditor — flyweights are GC-traced via UPROPERTY and collected
 * naturally when the subsystem is destroyed during GEditor teardown.
 */
UCLASS(MinimalAPI)
class UMaterialShaderValueTypeSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/** Get or create the flyweight for a given (EValueType, bIsHalf) pair. */
	UMaterialShaderValueTypeObject* GetOrCreate(UE::Shader::EValueType InType, bool bInIsHalf = false);

private:
	/* Key adds bIsHalf to the high bit of an EValueType byte. */
	UPROPERTY()
	TMap<uint8, TObjectPtr<UMaterialShaderValueTypeObject>> Flyweights;
};
