// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Conditions/AvaTransitionConditionBlueprint.h"
#include "Misc/ScopeExit.h"

bool UAvaTransitionConditionBlueprint::TestCondition(FStateTreeExecutionContext& InContext) const
{
	if (bHasTestCondition)
	{
		BehaviorInstanceCache.SetCachedInstanceDataFromContext(InContext);
		ON_SCOPE_EXIT
		{
			BehaviorInstanceCache.ClearCachedInstanceData();
		};
		return Super::TestCondition(InContext);
	}
	return false;
}

const FAvaTransitionBehaviorInstanceCache& UAvaTransitionConditionBlueprint::GetBehaviorInstanceCache() const
{
	return BehaviorInstanceCache;
}
