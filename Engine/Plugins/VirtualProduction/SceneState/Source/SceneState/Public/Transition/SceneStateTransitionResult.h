// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SceneStateTransitionResult.generated.h"

/** The result output of a transition graph evaluation */
USTRUCT(BlueprintInternalUseOnly)
struct FSceneStateTransitionResult
{
	GENERATED_BODY()

	/** Indicator of whether the transition condition succeeded */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Scene State Transition")
	bool bCanTransition = true;
};
