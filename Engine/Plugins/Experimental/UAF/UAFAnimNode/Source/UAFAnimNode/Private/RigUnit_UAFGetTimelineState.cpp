// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/RigUnit_UAFGetTimelineState.h"

#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAFLogging.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_UAFGetTimelineState)

FRigUnit_UAFGetTimelineState_Execute()
{
	using namespace UE::UAF;

	TimelineState = FUAFAnimNodeTimelineState();
	bValid = false;

	// The update context only lives on this thread while a graph traversal is running
	FUAFAnimGraphUpdateContext* Context = FUAFAnimGraphUpdateContext::GetCurrentFromTLS();
	if (Context == nullptr)
	{
		UAF_RIGUNIT_LOG(Warning, TEXT("Get Timeline State executed outside of an anim node update, no timeline state is available."));
		return;
	}

	const FUAFAnimNode* CurrentUpdatingNode = Context->GetCurrentActiveNode();
	if (!ensureMsgf(CurrentUpdatingNode, TEXT("Found update context but no updating node. Should not happen. Issue in UAF node update logic.")))
	{
		return;
	}

	const IUAFAnimNodeTimeline* Timeline = CurrentUpdatingNode->FindInterface<IUAFAnimNodeTimeline>();
	if (Timeline == nullptr)
	{
		return;
	}

	Timeline->GetTimelineState(TimelineState);
	bValid = true;
}
