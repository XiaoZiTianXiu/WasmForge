// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerNodes/MovieSceneAnimBusReadNode.h"
#include "AnimMixerDescReconcile.h"

#include "AnimMixerOps/MovieSceneAnimMixerBlendOps.h"
#include "Systems/MovieSceneAnimMixerSystem.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneAnimBusReadNode)

UE::UAF::FUAFAnimNodePtr FMovieSceneAnimBusReadDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	return UE::UAF::MakeAnimNode<UE::MovieScene::FMovieSceneAnimBusReadNode>(Context, *this);
}

namespace UE::MovieScene
{

FMovieSceneAnimBusReadNode::FMovieSceneAnimBusReadNode(
	UE::UAF::FUAFAnimGraphUpdateContext& Context,
	const FMovieSceneAnimBusReadDesc& InDesc)
	: UE::UAF::FUAFAnimNode(Context)
	, Desc(InDesc)
{
	InitializeAs<FMovieSceneAnimBusReadNode>(Context);

	// A bus with no writer contributes nothing, and the null op is how a leaf says so. Producing a
	// reference pose instead would commit to a value space that only the consumer of the pose knows.
	AddChild(nullptr);
	SetPostAnimOp(UE::UAF::FUAFNullAnimOp::Get());
}

void FMovieSceneAnimBusReadNode::PreUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context)
{
	using namespace UE::UAF;

	FUAFAnimNode::PreUpdate(Context);

	const FAnimMixerNodeDescPtr Published = Desc.BusData.IsValid() ? Desc.BusData->NodeDesc : nullptr;

	if (Published == LastPublished)
	{
		return;
	}
	LastPublished = Published;

	const bool bHasTree = Published.IsValid() && Published->IsValid();
	if (bHasTree && HostedTree.IsValid() && ReconcileMixerTree(HostedTree, Published))
	{
		return;
	}

	// Rebuilding discards whatever the hosted nodes have accumulated, so this only happens when the
	// writing mixer publishes a tree of a different shape.
	SetChildAt(0, nullptr);
	HostedTree.Reset();

	if (bHasTree)
	{
		HostedTree = MakeShared<TInstancedStruct<FUAFAnimNodeDesc>>(*Published);
		SetChildAt(0, HostedTree->Get<FUAFAnimNodeDesc>().CreateInstance(Context));
	}

	// With a child the node passes its pose through; without one it produces an empty input for
	// whatever consumes it to reason about.
	SetPostAnimOp(HasChildren() && GetChildAt(0) ? nullptr : UE::UAF::FUAFNullAnimOp::Get());
}

#if UAF_TRACE_ENABLED
FString FMovieSceneAnimBusReadNode::GetDebugName() const
{
	return FString::Printf(TEXT("Anim Bus Read (%s)"), *Desc.BusName.ToString());
}

UStruct* FMovieSceneAnimBusReadNode::GetDebugStruct() const
{
	return FMovieSceneAnimBusReadDesc::StaticStruct();
}
#endif

} // namespace UE::MovieScene

UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneAnimBusReadDesc)
