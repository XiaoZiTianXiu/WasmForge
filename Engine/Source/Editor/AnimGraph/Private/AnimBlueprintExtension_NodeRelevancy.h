// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimBlueprintExtension.h"
#include "Animation/AnimSubsystem_NodeRelevancy.h"
#include "AnimBlueprintExtension_NodeRelevancy.generated.h"

UCLASS(MinimalAPI)
class UAnimBlueprintExtension_NodeRelevancy : public UAnimBlueprintExtension
{
	GENERATED_BODY()

private:
	UPROPERTY()
	FAnimSubsystemInstance_NodeRelevancy Subsystem;
};