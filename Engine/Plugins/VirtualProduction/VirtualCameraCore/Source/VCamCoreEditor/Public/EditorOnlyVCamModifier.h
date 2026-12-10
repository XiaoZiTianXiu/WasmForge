// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modifier/VCamModifier.h"
#include "EditorOnlyVCamModifier.generated.h"

/**
 * A modifier that only exists in uncooked builds.
 */
UCLASS(Abstract)
class VCAMCOREEDITOR_API UEditorOnlyVCamModifier : public UVCamBlueprintModifier
{
	GENERATED_BODY()
public:

	//~ Begin UObject Interface
	virtual bool IsEditorOnly() const override { return true; }
	//~ End UObject Interface
};