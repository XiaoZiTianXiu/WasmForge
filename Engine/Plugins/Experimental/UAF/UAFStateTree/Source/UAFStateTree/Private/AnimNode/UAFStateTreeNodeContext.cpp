// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFStateTreeNodeContext.h"
#include "AnimNode/UAFStateTreeNode.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimNodes/UAFSimpleTransitionNode.h"

namespace UE::UAF::StateTree
{

void FUAFStateTreeNodeContext::QueryPlaybackInfo(FPlaybackInfo& OutPlaybackInfo) const
{
	if (AnimNode)
	{
		// todo: make templated GetInterface calls work correctly when called on a specific node type.
		if (const UE::UAF::IUAFAnimNodeTimeline* Timeline = AnimNode->FindInterface<IUAFAnimNodeTimeline>())
		{
			FUAFAnimNodeTimelineState TimelineState;
			Timeline->GetTimelineState(TimelineState);
			float Duration = TimelineState.Duration;
			float CurrentTime = TimelineState.CurrentTime;
			OutPlaybackInfo.PlaybackRatio = Duration > 0.f ? CurrentTime / Duration : 1.0f;
			OutPlaybackInfo.Duration = Duration;
			// todo: handle negative playback rates (need something exposed from ITimeline)
			OutPlaybackInfo.TimeLeft = Duration - CurrentTime;
			OutPlaybackInfo.bIsLooping = TimelineState.bIsLooping;
		}
	}
}

bool FUAFStateTreeNodeContext::StartAnimation(const FUAFAnimNodeDesc* NodeData, const FUAFTransitionDesc* TransitionData) const
{
	if (Context && AnimNode)
	{
		AnimNode->BlendTo(*Context, NodeData, TransitionData);
		return true;
	}	
	return false;
}

bool FUAFStateTreeNodeContext::PushAssetOntoBlendStack(FGraphAssetHandleConstView InAsset, const FAlphaBlendArgs& InBlendArguments, const UUAFBlendProfile* BlendProfile) const
{
	using namespace UE::UAF;

	if (Context && AnimNode)
	{
		if (InAsset.IsValid())
		{
			AnimNode->BlendTo(*Context, InAsset);
			// todo: use InBlendArguments to create an appropriate Transition
			return true;
		}
	}
	return false;
}

FUAFAssetInstance* FUAFStateTreeNodeContext::GetVariablesOwner() const
{
	if (Context)
	{
		return Context->GetVariablesOwner();
	}
	return nullptr;
}

}
