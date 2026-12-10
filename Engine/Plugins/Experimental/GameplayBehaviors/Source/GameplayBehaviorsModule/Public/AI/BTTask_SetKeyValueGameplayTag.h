// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "BehaviorTree/Tasks/BTTask_BlackboardBase.h"
#include "AI/ValueOrBBKey_GameplayTag.h"

#include "BTTask_SetKeyValueGameplayTag.generated.h"

UCLASS(DisplayName = "Set GameplayTag Key")
class UBTTask_SetKeyValueGameplayTag : public UBTTask_BlackboardBase
{
	GENERATED_BODY()

public:
	UBTTask_SetKeyValueGameplayTag(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual FString GetStaticDescription() const override;

private:
	UPROPERTY(EditAnywhere, Category = Blackboard)
	FValueOrBBKey_GameplayTagContainer Value;
};