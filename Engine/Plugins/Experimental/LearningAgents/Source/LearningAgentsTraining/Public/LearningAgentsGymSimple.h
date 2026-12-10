// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "LearningAgentsGym.h"
#include "LearningAgentsGymSimple.generated.h"

#define UE_API LEARNINGAGENTSTRAINING_API

class UStaticMeshComponent;

/**
 * A simple gym template class that uses a static mesh as its training floor.
 */
UCLASS(MinimalAPI, ClassGroup = (LearningAgents), BlueprintType, Blueprintable)
class ALearningAgentsGymSimple : public ALearningAgentsGymBase
{
	GENERATED_BODY()
	
public:
	UE_API ALearningAgentsGymSimple();

	UPROPERTY(EditDefaultsOnly, Category = "LearningAgents")
	TObjectPtr<UStaticMeshComponent> SimpleGymFloor;

	UE_API virtual void GetGymExtents(FVector& OutMinExtents, FVector& OutMaxExtents) const override;

	UE_API virtual FRotator GenerateRandomRotationInGym() const override;

	UE_API virtual FVector GenerateRandomLocationInGym() const override;

	UE_API virtual FVector ProjectPointToGym(const FVector& InPoint) const override;
};

#undef UE_API
