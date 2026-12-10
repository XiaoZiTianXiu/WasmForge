// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/AnimNotifies/AnimNotify.h"
#include "CoreMinimal.h"

#include "AnimMixerParityTestNotify.generated.h"

/**
 * A notify that counts how many times it fires.
 *
 * Whether a notify reaches the character is the only thing worth asserting about notifies, and the
 * queues it passes through are drained as it goes, so nothing along the way can be inspected after
 * the fact. Counting at the point it is delivered is what makes it observable.
 */
UCLASS()
class UAnimMixerParityTestNotify : public UAnimNotify
{
	GENERATED_BODY()

public:

	virtual void Notify(USkeletalMeshComponent* MeshComponent, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override
	{
		++NumFired;
	}

	/** Reset by whichever test is about to count, since notifies arrive without a handle to check. */
	static int32 NumFired;
};
