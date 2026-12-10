// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerNodes/MovieSceneSequencerPlayerNode.h"
#include "AnimMixerDescReconcile.h"

#include "AnimMixerOps/MovieSceneAnimMixerBlendOps.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneSequencerPlayerNode)

UE::UAF::FUAFAnimNodePtr FMovieSceneSequencerPlayerNodeDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	return UE::UAF::MakeAnimNode<UE::MovieScene::FMovieSceneSequencerPlayerNode>(Context, *this);
}

namespace UE::MovieScene
{

FMovieSceneSequencerPlayerNode::FMovieSceneSequencerPlayerNode(
	UE::UAF::FUAFAnimGraphUpdateContext& Context,
	const FMovieSceneSequencerPlayerNodeDesc& InDesc)
	: UE::UAF::FUAFAnimNode(Context)
	, Desc(InDesc)
{
	InitializeAs<FMovieSceneSequencerPlayerNode>(Context);
}

void FMovieSceneSequencerPlayerNode::PreUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context)
{
	using namespace UE::UAF;

	const UAnimSequence* Sequence = Desc.Sequence;
	if (!Sequence)
	{
		// Nothing to sample, so the layer produces an empty input rather than a reference pose. Only
		// the consumer knows the space the pose is expected in, additive or otherwise.
		SetPostAnimOp(UE::UAF::FUAFNullAnimOp::Get());
		return;
	}

	if (DecompressAnimOp.GetAnimSequence() != Sequence
		|| bInitializedIsLooping != Desc.bIsLooping
		|| bInitializedExtractRootMotion != Desc.bExtractRootMotion)
	{
		constexpr bool bInterpolate = true;
		DecompressAnimOp.Initialize(Sequence, Desc.CurrentTime, Desc.bIsLooping, bInterpolate, Desc.bExtractRootMotion);
		DecompressAnimOp.SetDebugOwner(this);

		bInitializedIsLooping = Desc.bIsLooping;
		bInitializedExtractRootMotion = Desc.bExtractRootMotion;
	}

	// Set the sampling position outright rather than advancing by a delta, because the sequence owns
	// the time. The delta record still carries the previous position, so notifies resolve normally.
	DecompressAnimOp.SetSampleState(Desc.CurrentTime, Desc.DeltaTimeRecord);
	DecompressAnimOp.SetCapturedNotifyState(Context.GetTotalWeight(), Context.IsBlendingOut());
	DecompressAnimOp.SetExtractNotifies(Desc.bFireNotifies);
	DecompressAnimOp.SetSuppressForceRootLock(Desc.bSuppressForceRootLock);

	SetPostAnimOp(&DecompressAnimOp);

	UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "Asset", DecompressAnimOp.GetAnimSequence());
	UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "Time", Desc.CurrentTime);
	UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "Delta", Desc.DeltaTimeRecord.Delta);
}

void FMovieSceneSequencerPlayerNode::AddReferencedObjects(UE::UAF::FUAFAnimNode* This, FReferenceCollector& Collector)
{
	FMovieSceneSequencerPlayerNode* That = static_cast<FMovieSceneSequencerPlayerNode*>(This);
	Collector.AddPropertyReferencesWithStructARO(
		UE::UAF::FUAFDecompressAnimSequenceAnimOp::StaticStruct(), &That->DecompressAnimOp);
}

#if UAF_TRACE_ENABLED
FString FMovieSceneSequencerPlayerNode::GetDebugName() const
{
	if (const UAnimSequence* Sequence = DecompressAnimOp.GetAnimSequence())
	{
		return Sequence->GetName();
	}
	return TEXT("Sequencer Player");
}

UStruct* FMovieSceneSequencerPlayerNode::GetDebugStruct() const
{
	return FMovieSceneSequencerPlayerNodeDesc::StaticStruct();
}
#endif

} // namespace UE::MovieScene

UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneSequencerPlayerNodeDesc)
