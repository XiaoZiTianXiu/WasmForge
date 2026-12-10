// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "HAL/Platform.h"
#include "UObject/Object.h"

#include "AnimInstanceUninitializeTestTypes.generated.h"

/** Notify state for the anim instance uninitialize tests. Counts how often it is told that it ended. */
UCLASS(NotBlueprintable, HideDropdown)
class UAnimInstanceUninitializeTestNotifyState : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override
	{
		++NotifyEndCount;
	}

	static inline int32 NotifyEndCount = 0;
};

/** Listener for the anim instance uninitialize tests. Counts OnAllMontageInstancesEnded broadcasts. */
UCLASS()
class UAnimInstanceUninitializeTestListener : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION()
	void HandleAllMontageInstancesEnded()
	{
		++AllMontageInstancesEndedCount;
	}

	int32 AllMontageInstancesEndedCount = 0;
};
