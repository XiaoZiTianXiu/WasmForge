// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerStandaloneEvaluation.h"

#include "AnimMixerDescReconcile.h"
#include "AnimMixerOps/MovieSceneAnimMixerBlendOps.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonUtils.h"
#include "BonePose.h"
#include "Components/SkeletalMeshComponent.h"
#include "UAFDataRegistry.h"
#include "Engine/SkeletalMesh.h"
#include "GenerationTools.h"
#include "Misc/ScopeExit.h"
#include "ReferencePose.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"

namespace UE::MovieScene
{

bool FAnimMixerStandaloneEvaluator::Evaluate(
	const FAnimMixerStandaloneEvaluateArgs& Args,
	FAnimNextGraphLODPose& OutPose)
{
	using namespace UE::UAF;

	USkeletalMeshComponent* MeshComponent = Args.MeshComponent;
	if (!Args.NodeDesc.IsValid() || !Args.NodeDesc->IsValid() || !MeshComponent)
	{
		return false;
	}

	USkeletalMesh* SkeletalMesh = MeshComponent->GetSkeletalMeshAsset();
	USkeleton* Skeleton = SkeletalMesh ? SkeletalMesh->GetSkeleton() : nullptr;
	if (!Skeleton)
	{
		return false;
	}

	const int32 LODLevel = Args.LODLevel != INDEX_NONE ? Args.LODLevel : MeshComponent->GetPredictedLODLevel();

	FDataHandle RefPoseHandle = FDataRegistry::Get()->GetOrGenerateReferencePose(MeshComponent);
	const FReferencePose& RefPose = RefPoseHandle.GetRef<FReferencePose>();

	// Updating and evaluating a graph allocates on the mem stack. A host graph runs inside its
	// module's mark; standing one up here means establishing that scope ourselves.
	FMemMark Mark(FMemStack::Get());

	FUAFAnimGraphUpdateContext Context(MeshComponent, nullptr, GCReferences, Args.DeltaTime);

	if (Args.NodeDesc != LastAdopted)
	{
		LastAdopted = Args.NodeDesc;

		// Rebuilding would throw away everything the existing nodes have accumulated, so a tree of the
		// same shape has its values copied into the copy the nodes are already reading.
		const bool bReconciled = RootNode.IsValid() && ReconcileMixerTree(HostedTree, Args.NodeDesc);
		if (!bReconciled)
		{
			// The old nodes hold references into the old copy, so they go before it does.
			FAnimMixerNodeDescPtr NewHostedTree = MakeShared<TInstancedStruct<FUAFAnimNodeDesc>>(*Args.NodeDesc);
			RootNode = NewHostedTree->Get<FUAFAnimNodeDesc>().CreateInstance(Context);
			HostedTree = MoveTemp(NewHostedTree);

			// The base pose sits at the bottom of the tree under every blend and decoration, so it is
			// searched for rather than read off the root, and kept for as long as the tree lives.
			BasePoseNode = RootNode.IsValid() ? RootNode->FindInterface<FMovieSceneMixerBasePoseNode>() : nullptr;
		}
	}

	if (!RootNode.IsValid())
	{
		return false;
	}

	if (BasePoseNode)
	{
		BasePoseNode->SetExternalPose(Args.IncomingPose);
	}

	// The pointer is only good for the call it was handed to, and the tree outlives the call, so
	// clear it on every exit rather than only the successful one.
	ON_SCOPE_EXIT
	{
		if (BasePoseNode)
		{
			BasePoseNode->SetExternalPose(nullptr);
		}
	};

	const TArray<FUAFAnimOp*> AnimOps = UpdateGraph(Context, *RootNode);

	UAbstractSkeletonSetBinding* SetBinding = nullptr;
	UAbstractSkeletonLabelBinding* LabelBinding = nullptr;
	UE::UAF::AbstractSkeleton::FUtils::GetOrCreateDefaultBindings(Skeleton, SetBinding, LabelBinding);
	if (!SetBinding || !LabelBinding)
	{
		return false;
	}

	// Evaluation writes into the output rather than sizing it, so give it storage for this LOD first.
	constexpr bool bSetRefPose = true;
	OutPose.LODPose = FLODPoseHeap(RefPose, LODLevel, bSetRefPose, Args.bAdditive);

	FUAFEvaluateValuesArgs EvaluateArgs(
		MeshComponent, SetBinding, NAME_None, SkeletalMesh, LODLevel, LabelBinding, AnimOps, RefPose);

	EvaluateValues(EvaluateArgs, OutPose);

	return true;
}

FAnimMixerStandaloneEvaluator::~FAnimMixerStandaloneEvaluator()
{
	Reset();
}

void FAnimMixerStandaloneEvaluator::Reset()
{
	using namespace UE::UAF;

	if (RootNode.IsValid())
	{
		// Releasing the last reference to a node tears it down, and a node may only be torn down
		// while an update context is live. Stand a throwaway one up so it has somewhere to die.
		FMemMark Mark(FMemStack::Get());
		FUAFAnimGraphUpdateContext TeardownContext(nullptr, nullptr, GCReferences, 0.0f);
		RootNode = nullptr;
	}

	HostedTree.Reset();
	LastAdopted.Reset();
	BasePoseNode = nullptr;
}

bool EvaluateMixerOverPoseContext(
	FAnimMixerStandaloneEvaluator& Evaluator,
	const FAnimMixerNodeDescPtr& NodeDesc,
	USkeletalMeshComponent* MeshComponent,
	int32 LODLevel,
	float DeltaTime,
	FPoseContext& Output)
{
	using namespace UE::UAF;

	if (!NodeDesc.IsValid() || !MeshComponent)
	{
		return false;
	}

	FDataHandle RefPoseHandle = FDataRegistry::Get()->GetOrGenerateReferencePose(MeshComponent);
	const FReferencePose& RefPose = RefPoseHandle.GetRef<FReferencePose>();

	// What the graph produced up to this point becomes the pose the mixer layers over, in whichever
	// space the host is working in. Building it absolute where the host is additive would have the
	// mixer blend delta transforms as though they were a pose.
	constexpr bool bSetRefPose = true;
	const bool bIncomingIsAdditive = Output.ExpectsAdditivePose();
	FAnimNextGraphLODPose IncomingPose;
	IncomingPose.LODPose = FLODPoseHeap(RefPose, LODLevel, bSetRefPose, bIncomingIsAdditive);
	FGenerationTools::RemapPose(Output, IncomingPose.LODPose);
	IncomingPose.Curves.CopyFrom(Output.Curve);
	IncomingPose.Attributes.CopyFrom(Output.CustomAttributes);

	FAnimMixerStandaloneEvaluateArgs Args;
	Args.NodeDesc = NodeDesc;
	Args.MeshComponent = MeshComponent;
	Args.DeltaTime = DeltaTime;
	Args.LODLevel = LODLevel;
	Args.IncomingPose = &IncomingPose;
	Args.bAdditive = Output.ExpectsAdditivePose();

	FAnimNextGraphLODPose ResultPose;
	if (!Evaluator.Evaluate(Args, ResultPose))
	{
		return false;
	}

	FGenerationTools::RemapPose(ResultPose.LODPose, Output);
	Output.Curve.CopyFrom(ResultPose.Curves);
	FGenerationTools::RemapAttributes(ResultPose.LODPose, ResultPose.Attributes, Output);
	return true;
}

} // namespace UE::MovieScene
