// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaTransitionNode.h"
#include "AvaTransitionContext.h"
#include "AvaTransitionSubsystem.h"
#include "StateTreeLinker.h"

bool FAvaTransitionNode::LinkNode(FStateTreeLinker& InLinker)
{
	InLinker.LinkExternalData(TransitionContextHandle);
	InLinker.LinkExternalData(TransitionSubsystemHandle);
	return true;
}
