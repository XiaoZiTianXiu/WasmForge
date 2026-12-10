// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "EngineDefines.h"
#include "BrainComponent.h"
#include "HTNPlanner.h"
#include "HTNBrainComponent.generated.h"

UCLASS()
class HTNPLANNER_API UHTNBrainComponent : public UBrainComponent
{
	GENERATED_BODY()

public:
	UHTNBrainComponent(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

protected:
	FHTNPlanner Planner;
};