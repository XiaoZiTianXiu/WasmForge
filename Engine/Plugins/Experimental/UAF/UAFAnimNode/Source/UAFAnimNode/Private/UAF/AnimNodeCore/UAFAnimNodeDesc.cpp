// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"

#include "UAF/AnimNodes/UAFNullPoseNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFAnimNodeDesc)

namespace UE::UAF
{
	FUAFAnimNodePtr FUAFAnimNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		// A subclass must implement this function. Reaching this code is an error in the program.
		ensureMsgf(false, TEXT("FUAFAnimNodeDesc::CreateInstance Unimplemented!!"));

		// CreateInstance should never return a null pointer, instead we should return a null pose.
		return MakeAnimNode<FUAFNullPoseNode>(Context);
	}

	void* FUAFAnimNodeDesc::FindInterfaceImpl(FUAFAnimNodeDescInterfaceId Id)
	{
		FUAFAnimNodeDescVisitorStack VisitorStack;
		VisitorStack.Add(this);

		while (!VisitorStack.IsEmpty())
		{
			FUAFAnimNodeDesc* Desc = VisitorStack.Pop(EAllowShrinking::No);
			if (Desc == nullptr) [[unlikely]]
			{
				// Skip null entries
				continue;
			}

			if (void* Result = Desc->GetInterface(Id, VisitorStack))
			{
				return Result;
			}
		}

		// Interface not found
		return nullptr;
	}
}
