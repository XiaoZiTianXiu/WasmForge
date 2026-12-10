// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BehaviorTree/Tasks/BTTask_RunBehavior.h"
#include "TestBTTask_RunBehavior.generated.h"

UCLASS(MinimalAPI, meta = (HiddenNode))
class UTestBTTask_RunBehavior : public UBTTask_RunBehavior
{
	GENERATED_UCLASS_BODY()
	
	/**
	 * Sets the subtree asset to run.
	 * @note This method has been added for test purpose only
	 * and should be called only before the task gets activated.
	 */
	void SetSubtreeAsset(UBehaviorTree* Asset)
	{
		BehaviorAsset = Asset;
	}
};
