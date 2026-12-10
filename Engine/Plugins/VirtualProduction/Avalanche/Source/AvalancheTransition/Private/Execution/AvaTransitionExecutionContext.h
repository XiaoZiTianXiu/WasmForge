// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "StateTreeExecutionContext.h"
#include "AvaTransitionExecutionContext.generated.h"

struct FAvaTransitionBehaviorInstance;

USTRUCT()
struct FAvaTransitionExecutionExtension : public FStateTreeExecutionExtension
{
	GENERATED_BODY()

	virtual FString GetInstanceDescription(const FContextParameters& Context) const override;

	UPROPERTY()
	FString SceneDescription;
};

struct FAvaTransitionExecutionContext : FStateTreeExecutionContext
{
	FAvaTransitionExecutionContext(const FAvaTransitionBehaviorInstance& InBehaviorInstance, UObject& InOwner, const UStateTree& InStateTree, FStateTreeInstanceData& InInstanceData);

	/** Start executing. */
	EStateTreeRunStatus Start(const FInstancedPropertyBag* InitialParameters);

	const FAvaTransitionBehaviorInstance* GetBehaviorInstance() const
	{
		return &BehaviorInstance;
	}

private:
	const FAvaTransitionBehaviorInstance& BehaviorInstance;
};
