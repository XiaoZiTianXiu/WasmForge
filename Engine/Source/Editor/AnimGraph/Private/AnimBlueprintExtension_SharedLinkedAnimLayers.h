// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimBlueprintExtension.h"
#include "Animation/AnimSubsystem_SharedLinkedAnimLayers.h"
#include "AnimBlueprintExtension_SharedLinkedAnimLayers.generated.h"

UCLASS(MinimalAPI)
class UAnimBlueprintExtension_SharedLinkedAnimLayers : public UAnimBlueprintExtension
{
	GENERATED_BODY()

private:
	UPROPERTY()
	FAnimSubsystem_SharedLinkedAnimLayers Subsystem;
};