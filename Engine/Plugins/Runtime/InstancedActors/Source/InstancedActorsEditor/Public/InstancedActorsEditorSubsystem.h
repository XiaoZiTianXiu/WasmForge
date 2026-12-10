// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EditorSubsystem.h"
#include "InstancedActorsIndex.h"

#include "InstancedActorsEditorSubsystem.generated.h"

#define UE_API INSTANCEDACTORSEDITOR_API

class UInstancedActorsData;

/**
* Subsystem for exposing instanced actors functionality to blueprints
*/
UCLASS(MinimalAPI)
class UInstancedActorsEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:

	UFUNCTION(BlueprintPure, Category = "InstancedActors", meta = (DisplayName = "Get Instance Handle (by Index)"))
	static UE_API FInstancedActorsInstanceHandle GetInstanceHandle(UInstancedActorsData* InstanceData, int32 Index);
};

#undef UE_API
