// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFMoverInterpolatedPoseNode.h"

#include "Graph/UAFSystemOutputComponent.h"
#include "Module/AnimNextModuleInstance.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAFAssetInstance.h"
#include "UAFMoverOutputCache.h"
#include "UAFMoverTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFMoverInterpolatedPoseNode)

using namespace UE::UAF;

FUAFAnimNodePtr FUAFMoverInterpolatedPoseNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
{
	return MakeAnimNode<FUAFMoverInterpolatedPoseNode>(Context);
}

FUAFMoverInterpolatedPoseNode::FUAFMoverInterpolatedPoseNode(FUAFAnimGraphUpdateContext& Context)
	: FUAFAnimNode(Context)
{
	InitializeAs<FUAFMoverInterpolatedPoseNode>(Context);
	PoseOp.SetDebugOwner(this);
	SetPostAnimOp(&PoseOp);
}

void FUAFMoverInterpolatedPoseNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
{
	// Borrowed pointers from the previous update first; the op must never see last frame's data
	PoseOp.CachedLODPose = nullptr;
	PoseOp.CachedPoseSnapshot = nullptr;
	PoseOp.TargetRefPose = nullptr;
	PoseOp.SourceNamedSet = nullptr;

	FUAFAssetInstance* VariablesOwner = Context.GetVariablesOwner();
	FAnimNextModuleInstance* ModuleInstance = VariablesOwner ? VariablesOwner->GetRootInstance() : nullptr;
	if (!ModuleInstance)
	{
		return;
	}

	// The module's cache reads the Mover frame once per execution for every entry the graph consumes; the entry it
	// hands back is good until the next execution. Copied into the op's wrapper type here.
	const FUAFMoverPose* StepPose = ModuleInstance->GetOrAddComponent<FUAFMoverOutputCacheComponent>().Get<FUAFMoverPose>();
	if (!StepPose || StepPose->bIsRefPose || !StepPose->LODPose.IsValid())
	{
		return;
	}
	CachedPose.LODPose = StepPose->LODPose;
	PoseOp.CachedLODPose = &CachedPose;

	// The graph's reference pose, so the op can remap when the step pose came from a different skeleton
	if (const FUAFSystemOutputComponent* OutputComponent = ModuleInstance->TryGetComponent<FUAFSystemOutputComponent>())
	{
		const FAnimNextGraphReferencePose& GraphRefPose = OutputComponent->GetRefPose();
		if (GraphRefPose.ReferencePose.IsValid())
		{
			PoseOp.TargetRefPose = &GraphRefPose.ReferencePose.GetRef<TReferencePose<FDefaultAllocator, FDefaultSetAllocator>>();
		}
	}
}

#if UAF_TRACE_ENABLED
FString FUAFMoverInterpolatedPoseNode::GetDebugName() const
{
	return TEXT("Mover Interpolated Pose");
}

UStruct* FUAFMoverInterpolatedPoseNode::GetDebugStruct() const
{
	return FUAFMoverInterpolatedPoseNodeDesc::StaticStruct();
}
#endif
