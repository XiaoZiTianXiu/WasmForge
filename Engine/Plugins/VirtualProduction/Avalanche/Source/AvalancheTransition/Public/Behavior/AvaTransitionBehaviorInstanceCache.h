// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaTransitionScene.h"

class IAvaTransitionBehavior;
struct FAvaTransitionBehaviorInstance;
struct FAvaTransitionContext;
struct FStateTreeExecutionContext;

struct FAvaTransitionBehaviorInstanceCache
{
	AVALANCHETRANSITION_API const FAvaTransitionContext* GetTransitionContext() const;

	IAvaTransitionBehavior* GetTransitionBehavior() const;

	void SetCachedInstanceDataFromContext(const FStateTreeExecutionContext& InExecutionContext);

	void ClearCachedInstanceData();

private:
	FAvaTransitionSceneOwner CachedSceneOwner;

	const FAvaTransitionBehaviorInstance* CachedBehaviorInstance = nullptr;
};
