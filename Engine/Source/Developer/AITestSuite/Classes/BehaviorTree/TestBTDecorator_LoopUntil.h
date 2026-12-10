// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BehaviorTree/Decorators/BTDecorator_LoopUntil.h"
#include "TestBTDecorator_LoopUntil.generated.h"

/**
 * Loop until test version used for unit tests
 */
UCLASS(meta=(HiddenNode), MinimalAPI)
class UTestBTDecorator_LoopUntil : public UBTDecorator_LoopUntil
{
	GENERATED_BODY()
public:

	UTestBTDecorator_LoopUntil(const FObjectInitializer& ObjectInitializer);
	void SetRequiredResult(const EBTNodeResult::Type InRequiredResult);
};
