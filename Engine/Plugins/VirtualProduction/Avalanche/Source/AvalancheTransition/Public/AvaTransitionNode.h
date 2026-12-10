// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "StateTreeExecutionTypes.h"

class UAvaTransitionSubsystem;
struct FAvaTransitionContext;
struct FStateTreeLinker;

class FAvaTransitionNode
{
public:
	AVALANCHETRANSITION_API bool LinkNode(FStateTreeLinker& InLinker);

	TStateTreeExternalDataHandle<FAvaTransitionContext> TransitionContextHandle;

	TStateTreeExternalDataHandle<UAvaTransitionSubsystem> TransitionSubsystemHandle;
};
