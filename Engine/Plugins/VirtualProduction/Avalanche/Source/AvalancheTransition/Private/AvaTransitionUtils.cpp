// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaTransitionUtils.h"
#include "Behavior/AvaTransitionBehaviorActor.h"
#include "Execution/AvaTransitionExecutionContext.h"

namespace UE::AvaTransition
{

const FAvaTransitionBehaviorInstance* GetBehaviorInstance(const FStateTreeExecutionContext& InExecutionContext)
{
	UObject* Owner = InExecutionContext.GetOwner();
	if (ensure(Owner && Owner->IsA<AAvaTransitionBehaviorActor>()))
	{
		return static_cast<const FAvaTransitionExecutionContext&>(InExecutionContext).GetBehaviorInstance();
	}
	return nullptr;
}

}
