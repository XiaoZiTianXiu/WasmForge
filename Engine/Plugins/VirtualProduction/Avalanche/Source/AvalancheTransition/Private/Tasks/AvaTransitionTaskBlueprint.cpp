// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tasks/AvaTransitionTaskBlueprint.h"

EStateTreeRunStatus UAvaTransitionTaskBlueprint::EnterState(FStateTreeExecutionContext& InExecutionContext, const FStateTreeTransitionResult& InTransition)
{
	BehaviorInstanceCache.SetCachedInstanceDataFromContext(InExecutionContext);
	return Super::EnterState(InExecutionContext, InTransition);
}

void UAvaTransitionTaskBlueprint::ExitState(FStateTreeExecutionContext& InExecutionContext, const FStateTreeTransitionResult& InTransition)
{
	Super::ExitState(InExecutionContext, InTransition);
	BehaviorInstanceCache.ClearCachedInstanceData();
}

const FAvaTransitionBehaviorInstanceCache& UAvaTransitionTaskBlueprint::GetBehaviorInstanceCache() const
{
	return BehaviorInstanceCache;
}
