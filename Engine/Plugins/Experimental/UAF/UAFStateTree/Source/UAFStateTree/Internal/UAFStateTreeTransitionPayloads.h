// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "StateTreeTransitionPayload.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFTransitionDesc.h"

#include "UAFStateTreeTransitionPayloads.generated.h"

struct FStateTreeTransitionResult;

/**
 * Blend to use when the transition carrying this payload is taken.
 * The UAF Animation and UAF Graph tasks prefer it over their own default blend.
 */
USTRUCT(DisplayName = "UAF Blend")
struct UAFSTATETREE_API FUAFTransitionBlendPayload : public FStateTreeTransitionPayloadBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Blend)
	TInstancedStruct<UE::UAF::FUAFTransitionDesc> Transition;
};

namespace UE::UAF::StateTree
{
	/** @return the payload blend if the transition carries a valid one, otherwise the task default. Null means the blend stack's built-in blend. */
	UAFSTATETREE_API const FUAFTransitionDesc* PickTransitionBlend(const FStateTreeTransitionResult& Transition, const TInstancedStruct<FUAFTransitionDesc>& Default);
}
