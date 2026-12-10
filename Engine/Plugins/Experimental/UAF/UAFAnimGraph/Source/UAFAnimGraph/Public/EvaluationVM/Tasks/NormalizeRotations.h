// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EvaluationVM/EvaluationTask.h"

#include "NormalizeRotations.generated.h"

#define UE_API UAFANIMGRAPH_API

/*
 * Normalize Keyframe Rotations Task
 *
 * This pop the top keyframe from the VM keyframe stack, it normalizes its rotations, and pushes
 * back the result onto the stack.
 */
USTRUCT()
struct FAnimNextNormalizeKeyframeRotationsTask : public FAnimNextEvaluationTask
{
	GENERATED_BODY()

	DECLARE_ANIM_EVALUATION_TASK(FAnimNextNormalizeKeyframeRotationsTask)

	// Task entry point
	UE_API virtual void Execute(UE::UAF::FEvaluationVM& VM) const override;
};

#undef UE_API
