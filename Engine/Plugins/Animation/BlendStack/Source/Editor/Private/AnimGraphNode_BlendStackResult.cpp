// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGraphNode_BlendStackResult.h"
#include "AnimGraphNode_BlendStackInput.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGraphNode_BlendStackResult)

bool UAnimGraphNode_BlendStackResult::IsNodeRootSet() const
{
	if (!Pins.IsEmpty() && !Pins[0]->LinkedTo.IsEmpty())
	{
		if (UAnimGraphNode_BlendStackInput* InputNode = Cast<UAnimGraphNode_BlendStackInput>(Pins[0]->LinkedTo[0]->GetOuter()))
		{
			// If output is connected to input directly, graph is a no-op, unless OverridePlayrate is true. Consider it not set for pruning purposes.
			return InputNode->Node.bOverridePlayRate;
		}
	}

	return true;
}
