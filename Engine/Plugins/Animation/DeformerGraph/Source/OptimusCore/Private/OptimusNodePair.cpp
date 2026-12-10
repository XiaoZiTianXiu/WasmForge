// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OptimusNodePair.h"
#include "OptimusNode.h"
#include "IOptimusNodePairProvider.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(OptimusNodePair)



bool UOptimusNodePair::Contains(const UOptimusNode* InFirst, const UOptimusNode* InSecond) const
{
	return (First == InFirst && Second == InSecond) || (First == InSecond && Second == InFirst);	
}

bool UOptimusNodePair::Contains(const UOptimusNode* InNode) const
{
	return First == InNode || Second == InNode;	
}

UOptimusNode* UOptimusNodePair::GetNodeCounterpart(const UOptimusNode* InNode) const
{
	if (First == InNode)
	{
		return Second;
	}

	if (Second == InNode)
	{
		return First;
	}

	return nullptr;
}
