// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "BehaviorTree/BTTaskNode.h"
#include "TestBTTask_ToggleFlag.generated.h"

UCLASS(meta=(HiddenNode))
class UTestBTTask_ToggleFlag : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UTestBTTask_ToggleFlag(const FObjectInitializer& ObjectInitializer);

	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;

	UPROPERTY()
	int32 LogIndex;

	UPROPERTY()
	FName KeyName;

	UPROPERTY()
	int32 NumToggles;

	UPROPERTY()
	TEnumAsByte<EBTNodeResult::Type> TaskResult;
};
