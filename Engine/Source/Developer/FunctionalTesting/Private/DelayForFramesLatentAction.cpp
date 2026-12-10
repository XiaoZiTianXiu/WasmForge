// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "DelayForFramesLatentAction.h"
#include "Engine/LatentActionManager.h"

FDelayForFramesLatentAction::FDelayForFramesLatentAction(const FLatentActionInfo& LatentInfo, int32 NumFrames)
	: ExecutionFunction(LatentInfo.ExecutionFunction)
	, OutputLink(LatentInfo.Linkage)
	, CallbackTarget(LatentInfo.CallbackTarget)
	, FramesRemaining(NumFrames)
{
}

FDelayForFramesLatentAction::~FDelayForFramesLatentAction()
{
}

void FDelayForFramesLatentAction::UpdateOperation(FLatentResponse& Response)
{
	--FramesRemaining;
	Response.FinishAndTriggerIf(FramesRemaining <= 0, ExecutionFunction, OutputLink, CallbackTarget);
}

#if WITH_EDITOR
FString FDelayForFramesLatentAction::GetDescription() const
{
	return FString::Printf(TEXT("Delay (%d frames remaining)"), FramesRemaining);
}
#endif
