// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ToolMenuContext.h"
#include "SkeletalMeshEditorContextMenuContext.generated.h"

UCLASS(MinimalAPI)
class USkeletalMeshEditorContextMenuContext : public UObject
{
	GENERATED_BODY()

public:
	// The LOD index that was clicked
	int32 LodIndex = INDEX_NONE;

	// The section index that was clicked
	int32 SectionIndex = INDEX_NONE;
};
