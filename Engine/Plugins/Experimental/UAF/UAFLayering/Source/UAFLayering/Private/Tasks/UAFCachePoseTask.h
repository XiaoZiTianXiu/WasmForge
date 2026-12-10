// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimNextStats.h"
#include "EvaluationVM/EvaluationTask.h"
#include "Stats/Stats.h"

#include "UAFCachePoseTask.generated.h"


DECLARE_CYCLE_STAT_EXTERN(TEXT("UAF Task: CachePose"), STAT_AnimNext_Task_CachePose, STATGROUP_AnimNext, UAFLAYERING_API);

#define UE_API UAFLAYERING_API

USTRUCT()
struct FUAFCachePoseTask : public FAnimNextEvaluationTask
{
	GENERATED_BODY()

	DECLARE_ANIM_EVALUATION_TASK(FUAFCachePoseTask)
	
	static UE_API FUAFCachePoseTask Make();
	
	// Task Entry point
	UE_API virtual void Execute(UE::UAF::FEvaluationVM& VM) const override;
};

#undef UE_API
