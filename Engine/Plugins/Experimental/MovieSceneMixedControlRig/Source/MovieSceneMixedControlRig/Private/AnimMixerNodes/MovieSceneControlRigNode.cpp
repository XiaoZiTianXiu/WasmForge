// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerNodes/MovieSceneControlRigNode.h"

#include "AnimMixerNodes/MovieSceneAnimMixerContainerNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneControlRigNode)

UE::UAF::FUAFAnimNodePtr FMovieSceneControlRigNodeDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	return UE::UAF::MakeAnimNode<UE::MovieScene::FMovieSceneControlRigNode>(Context, *this);
}

namespace UE::MovieScene
{

FMovieSceneControlRigInputPoseAnimOp::FMovieSceneControlRigInputPoseAnimOp()
	: UE::UAF::FUAFAnimOp(0, 1)
{
	InitializeAs<FMovieSceneControlRigInputPoseAnimOp>();
}

void FMovieSceneControlRigInputPoseAnimOp::EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator)
{
	const int32 DepthBefore = Evaluator.GetEvaluationStack().Num();

	DuplicateOp.EvaluateValues(Evaluator);

	if (Evaluator.GetEvaluationStack().Num() == DepthBefore)
	{
		UE::UAF::FUAFNullAnimOp::Get()->EvaluateValues(Evaluator);
	}
}

FMovieSceneControlRigNode::FMovieSceneControlRigNode(
	UE::UAF::FUAFAnimGraphUpdateContext& Context,
	const FMovieSceneControlRigNodeDesc& InDesc)
	: UE::UAF::FUAFAnimNode(Context)
	, Desc(InDesc)
{
	InitializeAs<FMovieSceneControlRigNode>(Context);

	PostAnimOps[0] = &InputPoseOp;
	PostAnimOps[1] = &ControlRigOp;
	PostAnimOpsView = UE::UAF::FUAFAnimOpArrayView::Make(PostAnimOps);
}

void FMovieSceneControlRigNode::PreUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context)
{
	using namespace UE::UAF;

	UControlRig* ControlRig = Desc.ControlRig;
	if (!ControlRig)
	{
		SetPostAnimOp(FUAFNullAnimOp::Get());
		return;
	}

	// Only ever on a rig this node has not seen. Initialising re-initialises the rig itself, and the
	// sequence has already pushed this evaluation's control values into it by the time this runs, so
	// doing it again would animate the rig from its defaults instead.
	if (ControlRigOp.GetControlRig() != ControlRig)
	{
		// Sequencer owns the rig, so there is no asset reference to build one from, and it has already
		// been initialized and had this evaluation's control values pushed into it.
		constexpr bool bInitializeControlRig = false;
		ControlRigOp.Initialize(FControlRigAssetStrongReference(), ControlRig, Settings, nullptr, bInitializeControlRig);
	}

	// The rig keeps its delta as state rather than taking one per evaluation, so it has to be given one
	// here. It stays on the graph's clock rather than the sequence's where a container has put one in
	// effect, because a rig simulates against real time: it carries on running while the playhead is
	// still, and playing a sequence at rate is not meant to run the simulation at rate with it.
	float DeltaTime = Context.GetDeltaTime();
	if (const FMovieSceneMixerGraphClock* GraphClock = Context.FindScoped<FMovieSceneMixerGraphClock>())
	{
		DeltaTime = GraphClock->DeltaTime;
	}

	ControlRig->SetDeltaTime(DeltaTime);

#if UE_ENABLE_DEBUG_DRAWING
	ControlRigOp.SetComponentTransform(Desc.ComponentTransform);
#endif

	SetPostAnimOp(&PostAnimOpsView);

	UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "ControlRig", ControlRig);
}

void FMovieSceneControlRigNode::AddReferencedObjects(UE::UAF::FUAFAnimNode* This, FReferenceCollector& Collector)
{
	FMovieSceneControlRigNode* That = static_cast<FMovieSceneControlRigNode*>(This);
	Collector.AddPropertyReferencesWithStructARO(UE::UAF::FUAFControlRigAnimOp::StaticStruct(), &That->ControlRigOp);
}

#if UAF_TRACE_ENABLED
FString FMovieSceneControlRigNode::GetDebugName() const
{
	if (const UControlRig* ControlRig = Desc.ControlRig)
	{
		return ControlRig->GetName();
	}
	return TEXT("Sequencer Control Rig");
}

UStruct* FMovieSceneControlRigNode::GetDebugStruct() const
{
	return FMovieSceneControlRigNodeDesc::StaticStruct();
}
#endif

} // namespace UE::MovieScene
