// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldConditionTools.h"

#include "StructUtils/InstancedStruct.h"
#include "WorldConditionBase.h"
#include "WorldConditionQuery.h"

FText UWorldConditionTools::GetQueryDescription(const FWorldConditionQueryDefinition& QueryDefinition)
{
	return QueryDefinition.GetDescription();
}

FText UWorldConditionTools::GetConditionDescription(const FInstancedStruct& Condition)
{
	if (const FWorldConditionBase* const WorldCondition = Condition.GetPtr<FWorldConditionBase>())
	{
		return WorldCondition->GetDescription();
	}
	return FText::GetEmpty();
}

bool UWorldConditionTools::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	return Provider->IsRestricted();
}
