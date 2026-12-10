// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerOutputTakeover.h"

#include "Components/SkeletalMeshComponent.h"
#include "Module/AnimNextModuleInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimMixerOutputTakeover)

FMovieSceneMixerOutputTakeoverComponent::~FMovieSceneMixerOutputTakeoverComponent()
{
	// The filter is a pointer to this, so it has to come off before this goes away. The module owns the
	// component, so by here the module is tearing down and the call is the last thing to touch it.
	if (FilterHandle.IsValid())
	{
		UE::UAF::RemoveSystemOutputFilter(GetModuleInstance(), FilterHandle);
		FilterHandle.Reset();
	}
}

void FMovieSceneMixerOutputTakeoverComponent::SetMixerTree(
	const UE::MovieScene::FAnimMixerNodeDescPtr& InNodeDesc,
	USkeletalMeshComponent* InMeshComponent,
	ETickingGroup InTakeoverTickGroup)
{
	HostedTree = InNodeDesc;
	MeshComponent = InMeshComponent;
	TakeoverTickGroup = InTakeoverTickGroup;

	const bool bWantsFilter = HostedTree.IsValid() && HostedTree->IsValid() && MeshComponent != nullptr;
	if (bWantsFilter == FilterHandle.IsValid())
	{
		return;
	}

	if (bWantsFilter)
	{
		FilterHandle = UE::UAF::AddSystemOutputFilter(GetModuleInstance(), this);
	}
	else
	{
		UE::UAF::RemoveSystemOutputFilter(GetModuleInstance(), FilterHandle);
		FilterHandle.Reset();

		// Nothing will run this tree again, and keeping the nodes alive would keep whatever they hold
		// alive with them.
		Evaluator.Reset();
	}
}

void FMovieSceneMixerOutputTakeoverComponent::OnBeginExecution(float InDeltaTime)
{
	DeltaTime = InDeltaTime;
}

void FMovieSceneMixerOutputTakeoverComponent::FilterSystemOutput(
	const UE::UAF::FModuleTaskContext& InContext,
	FAnimNextGraphLODPose& InOutPose,
	const FAnimNextGraphReferencePose& InRefPose,
	int32 InLOD,
	TOptional<ETickingGroup> InTickGroup)
{
	// Later phases write over whatever this leaves behind, which is how physics and movement corrections
	// still land on top of the sequence rather than being replaced by it.
	if (!InTickGroup.IsSet() || InTickGroup.GetValue() != TakeoverTickGroup)
	{
		return;
	}

	USkeletalMeshComponent* Component = MeshComponent;
	if (!HostedTree.IsValid() || !HostedTree->IsValid() || Component == nullptr)
	{
		return;
	}

	UE::MovieScene::FAnimMixerStandaloneEvaluateArgs Args;
	Args.NodeDesc = HostedTree;
	Args.MeshComponent = Component;
	Args.DeltaTime = DeltaTime;
	Args.IncomingPose = &InOutPose;

	// The pose being replaced was built at the system's LOD, and the two can disagree while a LOD
	// transition is in flight, which would blend poses of different bone counts.
	Args.LODLevel = InLOD;

	FAnimNextGraphLODPose Result;
	if (Evaluator.Evaluate(Args, Result))
	{
		InOutPose = MoveTemp(Result);
	}
}
