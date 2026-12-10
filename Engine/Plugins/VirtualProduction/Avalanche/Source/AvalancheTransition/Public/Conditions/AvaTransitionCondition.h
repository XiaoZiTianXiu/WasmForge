// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaTransitionNode.h"
#include "StateTreeConditionBase.h"
#include "StateTreeExecutionTypes.h"
#include "AvaTransitionCondition.generated.h"

USTRUCT(Category="Transition Logic", meta=(Hidden))
struct FAvaTransitionCondition : public FStateTreeConditionBase
#if CPP
	, public FAvaTransitionNode
#endif
{
	GENERATED_BODY()

	//~ Begin FStateTreeNodeBase
	virtual bool Link(FStateTreeLinker& InLinker) override { return LinkNode(InLinker); }
	//~ End FStateTreeNodeBase
};
