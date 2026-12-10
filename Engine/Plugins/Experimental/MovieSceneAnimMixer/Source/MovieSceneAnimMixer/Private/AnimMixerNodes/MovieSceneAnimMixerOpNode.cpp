// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerNodes/MovieSceneAnimMixerOpNode.h"
#include "AnimMixerDescReconcile.h"
#include "AnimMixerNodes/MovieSceneAnimMixerScopeNode.h"

#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneAnimMixerOpNode)

UE::UAF::FUAFAnimNodePtr FMovieSceneAnimMixerOpDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	return UE::UAF::MakeAnimNode<UE::MovieScene::FMovieSceneAnimMixerOpNode>(Context, *this);
}

UE::UAF::FUAFAnimNodePtr FMovieSceneAnimMixerCombineDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	return UE::UAF::MakeAnimNode<UE::MovieScene::FMovieSceneAnimMixerCombineNode>(Context, *this);
}

namespace UE::MovieScene
{

FMovieSceneAnimMixerOpNode::FMovieSceneAnimMixerOpNode(
	UE::UAF::FUAFAnimGraphUpdateContext& Context,
	const FMovieSceneAnimMixerOpDesc& InDesc)
	: UE::UAF::FUAFModifierAnimNode(Context)
	, Desc(InDesc)
{
	InitializeAs<FMovieSceneAnimMixerOpNode>(Context);
	InitializeModifier(Context, InDesc);

	Op = Desc.CreateOp();
}

void FMovieSceneAnimMixerOpNode::PreUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context)
{
	using namespace UE::UAF;

	FUAFModifierAnimNode::PreUpdate(Context);

	// The modifier base always supplies a child pose, an empty one when nothing is described, so the
	// op runs regardless and reasons about an empty input itself.
	if (Op.IsValid())
	{
		Desc.RefreshOp(*Op, FAnimMixerValueStore::FindVariables(Context));
		SetPostAnimOp(Op.Get());
	}
}

FMovieSceneAnimMixerCombineNode::FMovieSceneAnimMixerCombineNode(
	UE::UAF::FUAFAnimGraphUpdateContext& Context,
	const FMovieSceneAnimMixerCombineDesc& InDesc)
	: UE::UAF::FUAFAnimNode(Context)
	, Desc(InDesc)
{
	InitializeAs<FMovieSceneAnimMixerCombineNode>(Context);

	// The base is added first, so it evaluates first and sits underneath the layer on the pose stack.
	AddChild(InDesc.Base.IsValid() ? InDesc.Base.Get<UE::UAF::FUAFAnimNodeDesc>().CreateInstance(Context) : nullptr);
	AddChild(InDesc.Layer.IsValid() ? InDesc.Layer.Get<UE::UAF::FUAFAnimNodeDesc>().CreateInstance(Context) : nullptr);

	Op = Desc.CreateOp();
}

void FMovieSceneAnimMixerCombineNode::PostUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context)
{
	using namespace UE::UAF;

	FUAFAnimNode::PostUpdate(Context);

	if (Op.IsValid())
	{
		Desc.RefreshOp(*Op, FAnimMixerValueStore::FindVariables(Context));
		SetPostAnimOp(Op.Get());
	}
}

#if UAF_TRACE_ENABLED
FString FMovieSceneAnimMixerCombineNode::GetDebugName() const
{
	return Desc.StaticStruct()->GetName();
}

UStruct* FMovieSceneAnimMixerCombineNode::GetDebugStruct() const
{
	return FMovieSceneAnimMixerCombineDesc::StaticStruct();
}
#endif

#if UAF_TRACE_ENABLED
FString FMovieSceneAnimMixerOpNode::GetDebugName() const
{
	return Desc.StaticStruct()->GetName();
}

UStruct* FMovieSceneAnimMixerOpNode::GetDebugStruct() const
{
	return FMovieSceneAnimMixerOpDesc::StaticStruct();
}
#endif

} // namespace UE::MovieScene

UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneAnimMixerOpDesc)
UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneAnimMixerCombineDesc)
