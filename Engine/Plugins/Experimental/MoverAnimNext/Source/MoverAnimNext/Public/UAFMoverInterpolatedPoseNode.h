// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/AnimNext_LODPose.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimOps/UAFUseExternalPoseAnimOp.h"

#include "UAFMoverInterpolatedPoseNode.generated.h"

#define UE_API MOVERANIMNEXT_API

/**
 * Anim node that outputs the pose the Mover step produced, as interpolated for the current frame. Put it inside a
 * Run Anim Node wired to Write System Output. Outputs the reference pose when no Mover frame is available yet or
 * when that frame carries no pose.
 */
USTRUCT(DisplayName = "Mover Interpolated Pose")
struct FUAFMoverInterpolatedPoseNodeDesc : public UE::UAF::FUAFAnimNodeDesc
{
	GENERATED_BODY()

	UE_API virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
};

struct FUAFMoverInterpolatedPoseNode : public UE::UAF::FUAFAnimNode
{
	UAF_DECLARE_ANIMNODE(FUAFMoverInterpolatedPoseNode)

	UE_API explicit FUAFMoverInterpolatedPoseNode(UE::UAF::FUAFAnimGraphUpdateContext& Context);

	// FUAFAnimNode interface
	virtual void* GetInterface(UE::UAF::FUAFAnimNodeInterfaceId Id, UE::UAF::FUAFAnimNodeVisitorStack& VisitorStack) override
	{
		return nullptr;
	}
	UE_API virtual void PreUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context) override;
#if UAF_TRACE_ENABLED
	UE_API virtual FString GetDebugName() const override;
	UE_API virtual UStruct* GetDebugStruct() const override;
#endif

private:
	// Pushes CachedPose onto the evaluation stack, remapping bones when the graph skeleton differs from the pose skeleton.
	UE::UAF::FUAFUseExternalPoseAnimOp PoseOp;

	// Copy of the Mover frame pose for this update, in the wrapper that PoseOp consumes.
	FAnimNextGraphLODPose CachedPose;
};

#undef UE_API
