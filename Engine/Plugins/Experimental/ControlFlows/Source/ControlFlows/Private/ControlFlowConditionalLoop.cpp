// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlFlowConditionalLoop.h"
#include "ControlFlow.h"

FConditionalLoop::FConditionalLoop()
	: FlowLoop(MakeShared<FControlFlow>())
{}

FControlFlow& FConditionalLoop::SetCheckConditionFirst(bool bInValue)
{
	CheckConditionalFirst.Emplace(bInValue);
	return FlowLoop.Get();
}

FControlFlow& FConditionalLoop::ExecuteAtLeastOnce()
{
	return SetCheckConditionFirst(false);
}

FControlFlow& FConditionalLoop::CheckConditionFirst()
{
	return SetCheckConditionFirst(true);
}

FControlFlow& FConditionalLoop::RunLoopFirst()
{
	return SetCheckConditionFirst(false);
}
