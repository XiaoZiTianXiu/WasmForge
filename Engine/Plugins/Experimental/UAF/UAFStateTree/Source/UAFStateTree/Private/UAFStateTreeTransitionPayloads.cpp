// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFStateTreeTransitionPayloads.h"

#include "StateTreeExecutionTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFStateTreeTransitionPayloads)

namespace UE::UAF::StateTree
{
	const FUAFTransitionDesc* PickTransitionBlend(const FStateTreeTransitionResult& Transition, const TInstancedStruct<FUAFTransitionDesc>& Default)
	{
		if (const FUAFTransitionBlendPayload* Payload = Transition.FindPayload<FUAFTransitionBlendPayload>(); Payload && Payload->Transition.IsValid())
		{
			return Payload->Transition.GetPtr();
		}
		return Default.GetPtr();
	}
}
