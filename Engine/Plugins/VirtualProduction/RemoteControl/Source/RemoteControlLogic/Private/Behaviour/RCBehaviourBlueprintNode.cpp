// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Behaviour/RCBehaviourBlueprintNode.h"

bool URCBehaviourBlueprintNode::Execute_Implementation(URCBehaviour* InBehaviour) const
{
	return false;
}

void URCBehaviourBlueprintNode::PreExecute_Implementation(URCBehaviour* InBehaviour) const
{
}

bool URCBehaviourBlueprintNode::IsSupported_Implementation(URCBehaviour* InBehaviour) const
{
	return false;
}

void URCBehaviourBlueprintNode::OnPassed_Implementation(URCBehaviour* InBehaviour) const
{
}
