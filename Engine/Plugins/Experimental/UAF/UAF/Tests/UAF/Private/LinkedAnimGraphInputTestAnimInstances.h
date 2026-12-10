// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"

#include "LinkedAnimGraphInputTestAnimInstances.generated.h"

/**
 * Stands in for the outer anim blueprint of LinkedAnimGraphInputTests. Weight stores the value of the linked anim
 * graph node's Weight pin, which the node copies into the linked instance.
 */
UCLASS(HideDropdown)
class ULinkedAnimGraphInputTestOuterAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	UPROPERTY()
	float Weight = 0.0f;
};

/** The linked instance class that the outer's Weight pin was compiled against. */
UCLASS(HideDropdown)
class ULinkedAnimGraphInputTestFloatAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	UPROPERTY()
	float Weight = 0.0f;
};

/**
 * A linked instance class to switch to at runtime. Its Weight shares the name of the pin's property but not its
 * type, as can happen with any class passed to FAnimNode_LinkedAnimGraph::SetAnimClass.
 */
UCLASS(HideDropdown)
class ULinkedAnimGraphInputTestIntAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	UPROPERTY()
	int32 Weight = 0;
};
