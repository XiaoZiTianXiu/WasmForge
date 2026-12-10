// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerNodes/MovieSceneLegacyEvalTaskNode.h"
#include "AnimMixerDescReconcile.h"

#include "UAFDataRegistry.h"
#include "Engine/SkeletalMesh.h"
#include "EvaluationVM/EvaluationVM.h"
#include "EvaluationVM/KeyframeState.h"
#include "LODPose.h"
#include "ReferencePose.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/ValueRuntime/InteropUtils.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneLegacyEvalTaskNode)

UE::UAF::FUAFAnimNodePtr FMovieSceneLegacyEvalTaskDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	return UE::UAF::MakeAnimNode<UE::MovieScene::FMovieSceneLegacyEvalTaskNode>(Context, *this);
}

namespace UE::MovieScene
{

namespace Private
{

/** Builds a reference pose, for an output the op has to produce but has nothing to fill it with. */
static UE::UAF::FPoseValueBundleCoWRef MakeFallbackPose(const UE::UAF::FUAFAnimOpValueEvaluationContext& EvaluationContext)
{
	using namespace UE::UAF;

	FPoseValueBundleStack Empty(EvaluationContext.GetNamedSet());
	Empty.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local), { .TransformType = EvaluationContext.GetBoneTransformType() });

	return FPoseValueBundleCoWRef::MakeFrom(MoveTemp(Empty));
}

/**
 * Leaves the stack at the depth the op's declared arity promises.
 *
 * Everything downstream indexes the stack against the arity each op advertised, so an op that bails
 * out still has to consume its inputs and produce its outputs. What it was handed is passed through,
 * and any output it has nothing for falls back to the reference pose.
 */
static void SatisfyDeclaredArity(
	UE::UAF::TUAFStack<UE::UAF::FPoseValueBundleCoWRef>& Stack,
	const UE::UAF::FUAFAnimOpValueEvaluationContext& EvaluationContext,
	int32 NumInputs,
	int32 NumOutputs)
{
	using namespace UE::UAF;

	const int32 NumToConsume = FMath::Min<int32>(NumInputs, Stack.Num());

	TArray<FPoseValueBundleCoWRef, TInlineAllocator<4>> Consumed;
	Consumed.Reserve(NumToConsume);
	for (int32 Index = 0; Index < NumToConsume; ++Index)
	{
		Consumed.Add(Stack.Pop());
	}

	for (int32 Index = NumOutputs - 1; Index >= 0; --Index)
	{
		if (Index < Consumed.Num())
		{
			Stack.Push(MoveTemp(Consumed[Index]));
		}
		else
		{
			Stack.Push(MakeFallbackPose(EvaluationContext));
		}
	}
}

} // namespace Private

FMovieSceneLegacyEvalTaskAnimOp::FMovieSceneLegacyEvalTaskAnimOp(uint8 InNumInputs, uint8 InNumOutputs)
	: UE::UAF::FUAFAnimOp(InNumInputs, InNumOutputs)
{
	InitializeAs<FMovieSceneLegacyEvalTaskAnimOp>();
}

void FMovieSceneLegacyEvalTaskAnimOp::EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace UE::UAF;

	const FUAFAnimOpValueEvaluationContext& EvaluationContext = Evaluator.GetActiveEvaluationContext();
	TUAFStack<FPoseValueBundleCoWRef>& Stack = Evaluator.GetEvaluationStack();

	// Without a task to run the poses through, the declared arity still has to be honoured or the run
	// would end a pose deeper than everything downstream is indexed against.
	USkeletalMesh* SkeletalMesh = const_cast<USkeletalMesh*>(EvaluationContext.GetSkeletalMesh());
	if (!Task.IsValid() || !SkeletalMesh)
	{
		Private::SatisfyDeclaredArity(Stack, EvaluationContext, GetNumInputs(), GetNumOutputs());
		return;
	}

	const int32 LODLevel = Evaluator.GetCurrentLOD();

	FDataHandle RefPoseHandle = FDataRegistry::Get()->GetOrGenerateReferencePose(SkeletalMesh);
	const FReferencePose& RefPose = RefPoseHandle.GetRef<FReferencePose>();

	// No mem stack mark here. The bundle this pushes is allocated on the mem stack and has to outlive
	// the call, so it belongs to whichever mark the surrounding evaluation established.
	FEvaluationVM EvaluationVM(EEvaluationFlags::All, RefPose, LODLevel);

	// Hand the task the poses it expects to find already on the stack, oldest first so the task sees
	// the same ordering it would have inside a task program. Peeked poses are converted across too,
	// because the task reads them, but they are left on the stack rather than consumed. Only the
	// declared inputs are guaranteed to be there, so the peeked ones are clamped to what is present.
	const int32 NumToConsume = GetNumInputs();
	const int32 NumInputsToConvert = FMath::Min<int32>(GetNumInputs() + NumPeekedInputs, Stack.Num());
	for (int32 Index = NumInputsToConvert - 1; Index >= 0; --Index)
	{
		const FPoseValueBundleCoWRef* Input = Stack.Peek(Index);

		// The keyframe has to agree with the bundle on being additive, or the conversion refuses it.
		const FValueSpace InputValueSpace = Input->Get().GetValueSpace();
		const bool bInputIsAdditive = InputValueSpace.IsAdditive();

		FKeyframeState Keyframe = EvaluationVM.MakeUninitializedKeyframe(bInputIsAdditive);
		if (bInputIsAdditive)
		{
			// A task that applies an additive picks local or mesh space off these flags, so an input
			// arriving as a mesh space additive has to keep saying so on the way in.
			const bool bIsMeshSpaceAdditive = EnumHasAnyFlags(InputValueSpace.GetMixedSpaceFlags(), EMixedSpaceFlags::MeshRotation);
			Keyframe.Pose.Flags |= bIsMeshSpaceAdditive ? ELODPoseFlags::MeshSpaceAdditive : ELODPoseFlags::LocalSpaceAdditive;
		}

		ConvertBones(Input->Get(), Keyframe.Pose);
		ConvertCurves(Input->Get(), Keyframe.Curves);
		ConvertAttributes(Input->Get(), Keyframe.Attributes);
		EvaluationVM.PushValue(KEYFRAME_STACK_NAME, MakeUnique<FKeyframeState>(MoveTemp(Keyframe)));
	}

	for (int32 Index = 0; Index < NumToConsume; ++Index)
	{
		FPoseValueBundleCoWRef Consumed = Stack.Pop();
	}

	Task->Execute(EvaluationVM);

	// Drain the results before converting any of them, so they can be pushed back under the same
	// convention the inputs use: what sits deepest in the VM ends up deepest on the outer stack.
	TArray<TUniquePtr<FKeyframeState>, TInlineAllocator<4>> Results;
	Results.Reserve(GetNumOutputs());
	for (uint8 Index = 0; Index < GetNumOutputs(); ++Index)
	{
		TUniquePtr<FKeyframeState> Evaluated;
		if (!EvaluationVM.PopValue(KEYFRAME_STACK_NAME, Evaluated) || !Evaluated.IsValid())
		{
			break;
		}

		Results.Add(MoveTemp(Evaluated));
	}

	for (int32 Index = Results.Num(); Index < GetNumOutputs(); ++Index)
	{
		Stack.Push(Private::MakeFallbackPose(EvaluationContext));
	}

	for (int32 Index = Results.Num() - 1; Index >= 0; --Index)
	{
		const FKeyframeState& Evaluated = *Results[Index];

		const bool bIsAdditive = Evaluated.Pose.IsAdditive();

		FValueSpace OutputValueSpace;
		if (bIsAdditive && Evaluated.Pose.IsMeshSpaceAdditive())
		{
			OutputValueSpace = FValueSpace(EMixedSpaceFlags::MeshRotation, bIsAdditive);
		}
		else
		{
			OutputValueSpace = FValueSpace(EValueSpaceType::Local, bIsAdditive);
		}

		// Conversion writes into storage the bundle only has once it has been given a value space.
		FPoseValueBundleStack Output(EvaluationContext.GetNamedSet());
		Output.InitPoseWithValueSpace(OutputValueSpace, { .TransformType = EvaluationContext.GetBoneTransformType() });

		FPoseValueBundle& OutputPose = FPoseValueBundle::From(Output);
		ConvertBones(Evaluated.Pose, OutputPose);
		ConvertCurves(Evaluated.Curves, OutputPose);
		ConvertAttributes(Evaluated.Attributes, OutputPose);
		Stack.Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(Output)));
	}
}

FMovieSceneLegacyEvalTaskNode::FMovieSceneLegacyEvalTaskNode(
	UE::UAF::FUAFAnimGraphUpdateContext& Context,
	const FMovieSceneLegacyEvalTaskDesc& InDesc)
	: UE::UAF::FUAFAnimNode(Context)
	, Desc(&InDesc)
	, LegacyTaskOp(InDesc.NumInputs, InDesc.NumOutputs)
{
	InitializeAs<FMovieSceneLegacyEvalTaskNode>(Context);
}

void FMovieSceneLegacyEvalTaskNode::Rebind(const FMovieSceneLegacyEvalTaskDesc& InDesc)
{
	Desc = &InDesc;
}

void FMovieSceneLegacyEvalTaskNode::PreUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context)
{
	using namespace UE::UAF;

	// Producing systems swap the task object rather than the description, so pick it up each update.
	LegacyTaskOp.Task = Desc->Task;
	LegacyTaskOp.NumPeekedInputs = Desc->NumPeekedInputs;

	// The op stays installed without a task as well, because it is what honours the declared arity in
	// that case. A null op would consume nothing and leave the stack a pose deep per declared input.
	SetPostAnimOp(&LegacyTaskOp);
}

#if UAF_TRACE_ENABLED
FString FMovieSceneLegacyEvalTaskNode::GetDebugName() const
{
	return TEXT("Legacy Evaluation Task");
}

UStruct* FMovieSceneLegacyEvalTaskNode::GetDebugStruct() const
{
	return FMovieSceneLegacyEvalTaskDesc::StaticStruct();
}
#endif

} // namespace UE::MovieScene

UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneLegacyEvalTaskDesc)
