// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "StateTreeEvaluatorBase.h" 
#include "StateTreeTaskBase.h"

#include "AnimNextStateTreeTypes.generated.h"

UENUM()
enum class EStateTreeFunctionCallFrequency
{
	OnEnter,
	OnTick,
	OnCompleted,
	OnExit,
};

/**
 * Base struct for all AnimNext StateTree Evaluators.
 */
USTRUCT(meta = (DisplayName = "UAF Evaluator Base", Hidden))
struct UAFSTATETREE_API FAnimNextStateTreeEvaluatorBase : public FStateTreeEvaluatorBase
{
	GENERATED_BODY()
};

/**
 * Base struct for all AnimNext StateTree Tasks.
 */
USTRUCT(meta = (DisplayName = "UAF Task Base", Hidden))
struct UAFSTATETREE_API FAnimNextStateTreeTaskBase : public FStateTreeTaskBase
{
	GENERATED_BODY()

#if WITH_EDITOR
	virtual void GetObjectReferences(TArray<const UObject*>& OutReferencedObjects, const FStateTreeDataView InstanceDataView) const {} 
#endif // WITH_EDITOR
};
