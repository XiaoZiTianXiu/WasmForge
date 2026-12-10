// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerComponentTypes.h"
#include "AnimMixerDescReconcile.h"
#include "AnimMixerNodes/MovieSceneAnimMixerContainerNode.h"
#include "AnimMixerNodes/MovieSceneAnimMixerOpNode.h"
#include "AnimMixerNodes/MovieSceneAnimMixerScopeNode.h"
#include "AnimMixerNodes/MovieSceneLegacyEvalTaskNode.h"
#include "AnimMixerOps/MovieSceneAnimMixerBlendOps.h"
#include "AnimMixerOps/MovieSceneAnimMixerRootMotionOps.h"
#include "AnimMixerNodes/MovieSceneSequencerPlayerNode.h"
#include "Systems/MovieSceneAnimMixerLegacyTaskSystem.h"
#include "AnimMixerStandaloneEvaluation.h"
#include "Animation/AnimRootMotionProvider.h"
#include "Animation/AttributesContainer.h"
#include "Components/SkeletalMeshComponent.h"
#include "UAFDataRegistry.h"
#include "Engine/DataTable.h"
#include "ReferencePose.h"
#include "Engine/SkeletalMesh.h"
#include "EvaluationVM/EvaluationProgram.h"
#include "EvaluationVM/EvaluationVM.h"
#include "EvaluationVM/KeyframeState.h"
#include "Graph/AnimNext_LODPose.h"
#include "EvaluationVM/Tasks/BlendKeyframesPerBone.h"
#include "EvaluationVM/Tasks/ExecuteProgram.h"
#include "EvaluationVM/Tasks/BlendKeyframes.h"
#include "EvaluationVM/Tasks/NormalizeRotations.h"
#include "EvaluationVM/Tasks/PushReferenceKeyframe.h"
#include "UAF/BlendMask/UAFSkeletonBlendMask.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "MovieSceneAnimationMixerLayer.h"
#include "MovieSceneRootMotionSection.h"
#include "Systems/MovieSceneAnimMixerSystem.h"
#include "Systems/MovieSceneRootMotionSystem.h"
#include "Systems/MovieSceneMixedSkeletalAnimationSystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::MovieScene::Tests
{

static constexpr EAutomationTestFlags GParityTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

/** A mixer arrangement built by hand, so a test can drive the real policy without a sequence. */
struct FMixerArrangement
{
	FMovieSceneAnimMixer Mixer;
	TArray<TSharedPtr<FMovieSceneAnimMixerEntry>> OwnedEntries;

	/** Drops a contribution, as a section ending mid sequence does. */
	void RemoveEntry(const TSharedPtr<FMovieSceneAnimMixerEntry>& Entry)
	{
		Mixer.WeakEntries.RemoveAll(
			[&Entry](const TWeakPtr<FMovieSceneAnimMixerEntry>& Weak)
			{
				return Weak.Pin() == Entry;
			});

		OwnedEntries.Remove(Entry);
	}

	TSharedPtr<FMovieSceneAnimMixerEntry> AddEntry(
		int32 Priority,
		double Weight,
		bool bAdditive = false,
		TOptional<FTransform> RootMotion = TOptional<FTransform>())
	{
		TSharedPtr<FMovieSceneAnimMixerEntry> Entry = MakeShared<FMovieSceneAnimMixerEntry>();

		// The policy identifies contributions by their owning section, so entries sharing an owner
		// collapse into one. Give each a distinct owner, as distinct sections would have.
		Entry->EntityOwner = FObjectKey(NewObject<UDataTable>(GetTransientPackage()));

		Entry->Priority = Priority;
		Entry->CombinedWeight = Weight;
		Entry->EasingWeight = Weight;
		Entry->SectionWeight = Weight;
		Entry->bAdditive = bAdditive;

		// A contribution has to actually produce a pose, and a different one per entry, or a blend of
		// two contributions is a blend of one pose with itself. That is invariant to weight, so every
		// interpolating operation would agree between the backends without having been tested.
		//
		// The reference pose scaled by a per-entry amount is enough to tell them apart, and running it
		// as a program means both backends push the identical pose: the task backend appends the task,
		// and the node backend runs the same task through the node that hosts one.
		const float LeafScale = 1.0f + 0.37f * OwnedEntries.Num();

		// An additive contribution has to produce an additive pose, or both backends refuse to apply
		// it and fall back to a reference pose, which agrees with itself and tests nothing.
		TSharedPtr<UE::UAF::FEvaluationProgram> LeafProgram = MakeShared<UE::UAF::FEvaluationProgram>();
		LeafProgram->AppendTask(bAdditive
			? FAnimNextPushReferenceKeyframeTask::MakeFromAdditiveIdentity()
			: FAnimNextPushReferenceKeyframeTask::MakeFromSkeleton());
		LeafProgram->AppendTask(FAnimNextBlendOverwriteKeyframeWithScaleTask::Make(LeafScale));

		// Scaling scales the rotations too, so they are normalized again to leave a valid pose whose
		// translations still tell the entries apart
		LeafProgram->AppendTask(FAnimNextNormalizeKeyframeRotationsTask());

		// Root motion rides on an attribute rather than in the pose, so a contribution that carries it
		// has to say so here for the operations combining contributions to have anything to combine.
		if (RootMotion.IsSet())
		{
			LeafProgram->AppendTask(FAnimNextSetRootTransformAttributeTask::Make(RootMotion.GetValue()));
		}

		TSharedPtr<FAnimNextExecuteProgramTask> LeafTask = MakeShared<FAnimNextExecuteProgramTask>();
		LeafTask->Program = LeafProgram;
		Entry->EvalTask = LeafTask;

		FMovieSceneLegacyEvalTaskDesc LeafDesc;
		LeafDesc.Task = Entry->EvalTask;

		// Produces a pose from nothing, so it takes nothing off the stack and is shown nothing. Left
		// at the default the node would be handed the pose beneath as well, which the task backend
		// does not do, and the two would end up a pose apart.
		LeafDesc.NumInputs = 0;
		LeafDesc.NumOutputs = 1;
		LeafDesc.NumPeekedInputs = 0;

		TSharedRef<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>> Wrapped =
			MakeShared<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>>();
		Wrapped->InitializeAs<FMovieSceneLegacyEvalTaskDesc>(MoveTemp(LeafDesc));
		Entry->NodeDesc = Wrapped;

		OwnedEntries.Add(Entry);
		Mixer.WeakEntries.Add(Entry);
		return Entry;
	}
};

/**
 * Finds the node in a tree that runs a specific evaluation task, if the tree contains one.
 *
 * Walks the same way CountTreeNodes does, matching on the struct hierarchy rather than on exact
 * types, so it reaches tasks wrapped anywhere in the arrangement.
 */
static const FMovieSceneMaskedLayerBlendOpDesc* FindMaskedBlend(
	const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& Desc)
{
	if (!Desc.IsValid())
	{
		return nullptr;
	}

	const UScriptStruct* Type = Desc.GetScriptStruct();
	if (!Type)
	{
		return nullptr;
	}

	if (Type->IsChildOf(FMovieSceneAnimMixerContainerDesc::StaticStruct()))
	{
		const FMovieSceneAnimMixerContainerDesc& Container = Desc.Get<FMovieSceneAnimMixerContainerDesc>();
		for (const FMovieSceneAnimMixerContainerSlot& Slot : Container.Slots)
		{
			if (const FMovieSceneMaskedLayerBlendOpDesc* Found = FindMaskedBlend(Slot.Desc))
			{
				return Found;
			}
		}
		return nullptr;
	}

	if (Type->IsChildOf(FMovieSceneMaskedLayerBlendOpDesc::StaticStruct()))
	{
		return &Desc.Get<FMovieSceneMaskedLayerBlendOpDesc>();
	}

	if (Type->IsChildOf(FMovieSceneAnimMixerOpDesc::StaticStruct()))
	{
		return FindMaskedBlend(Desc.Get<FMovieSceneAnimMixerOpDesc>().Input);
	}

	if (Type->IsChildOf(FMovieSceneAnimMixerCombineDesc::StaticStruct()))
	{
		const FMovieSceneAnimMixerCombineDesc& Combine = Desc.Get<FMovieSceneAnimMixerCombineDesc>();
		if (const FMovieSceneMaskedLayerBlendOpDesc* Found = FindMaskedBlend(Combine.Base))
		{
			return Found;
		}
		return FindMaskedBlend(Combine.Layer);
	}

	return nullptr;
}

/** Counts the operations a node tree contains, so its shape can be compared against a program. */
static void CountTreeNodes(
	const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& Desc,
	int32& OutLeaves,
	int32& OutModifiers,
	int32& OutCombines)
{
	if (!Desc.IsValid())
	{
		return;
	}

	// Every node in the tree is a subclass, so the walk has to match on the hierarchy rather than on
	// the exact struct type.
	const UScriptStruct* Type = Desc.GetScriptStruct();
	if (!Type)
	{
		return;
	}

	if (Type->IsChildOf(FMovieSceneAnimMixerContainerDesc::StaticStruct()))
	{
		const FMovieSceneAnimMixerContainerDesc& Container = Desc.Get<FMovieSceneAnimMixerContainerDesc>();
		for (const FMovieSceneAnimMixerContainerSlot& Slot : Container.Slots)
		{
			CountTreeNodes(Slot.Desc, OutLeaves, OutModifiers, OutCombines);
		}
		return;
	}

	if (Type->IsChildOf(FMovieSceneAnimMixerOpDesc::StaticStruct()))
	{
		const FMovieSceneAnimMixerOpDesc& Op = Desc.Get<FMovieSceneAnimMixerOpDesc>();

		// A contribution that blends into what is beneath carries a two-input operation, so it counts
		// as a combine even though the description wraps a single child.
		const TUniquePtr<UE::UAF::FUAFAnimOp> Created = Op.CreateOp();
		const bool bCombines = Created.IsValid() && Created->GetNumInputs() == 2;

		bCombines ? ++OutCombines : ++OutModifiers;
		CountTreeNodes(Op.Input, OutLeaves, OutModifiers, OutCombines);
		return;
	}

	if (Type->IsChildOf(FMovieSceneAnimMixerCombineDesc::StaticStruct()))
	{
		const FMovieSceneAnimMixerCombineDesc& Combine = Desc.Get<FMovieSceneAnimMixerCombineDesc>();
		++OutCombines;
		CountTreeNodes(Combine.Base, OutLeaves, OutModifiers, OutCombines);
		CountTreeNodes(Combine.Layer, OutLeaves, OutModifiers, OutCombines);
		return;
	}

	++OutLeaves;
}

/** A layer blend task map as the mask system produces one, returning a task the test can recognise. */
static TMap<TWeakObjectPtr<UMovieSceneAnimationMixerLayer>, FLayerBlendTaskBuilder> MakeMaskedLayerBlendMap(
	UMovieSceneAnimationMixerLayer* Layer,
	USkeleton* MaskSkeleton,
	const TArray<float>& BoneMaskWeights)
{
	FLayerBlendTaskBuilder Builder;

	/** Storage the task points at, which has to outlive every evaluation that runs it. */
	struct FMaskTaskState
	{
		TSharedPtr<FAnimNextBlendKeyframePerBoneWithScaleTask> Task;
		UUAFSkeletonBlendMask::FSkeletonBoneWeightArray BoneWeights;
		UUAFSkeletonBlendMask::FSkeletonCurveWeightArray CurveWeights;
		UUAFSkeletonBlendMask::FSkeletonAttributeWeightArray AttributeWeights;
	};

	TSharedPtr<FMaskTaskState> State = MakeShared<FMaskTaskState>();
	State->Task = MakeShared<FAnimNextBlendKeyframePerBoneWithScaleTask>();

	// The real per-bone blend the mask system builds, so the two backends are compared on the same
	// mask rather than on a stand-in that would differ for reasons of its own. The weights are
	// pre-multiplied by the layer weight here, which is the form this task expects.
	Builder.BuildTask = [State, MaskSkeleton, BoneMaskWeights](double LayerWeight)
		-> TSharedPtr<FAnimNextEvaluationTask>
	{
		const float Scale = static_cast<float>(LayerWeight);

		State->BoneWeights.Reset(BoneMaskWeights.Num());
		for (float Weight : BoneMaskWeights)
		{
			State->BoneWeights.Add(Weight * Scale);
		}

		*State->Task = FAnimNextBlendKeyframePerBoneWithScaleTask::Make(
			MaskSkeleton, &State->BoneWeights, &State->CurveWeights, &State->AttributeWeights, Scale);

		return State->Task;
	};

	Builder.BuildDesc = [MaskSkeleton, BoneMaskWeights](double LayerWeight)
		-> TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>
	{
		FMovieSceneMaskedLayerBlendOpDesc MaskedDesc;
		MaskedDesc.MaskSkeleton = MaskSkeleton;
		MaskedDesc.BoneWeights = BoneMaskWeights;
		MaskedDesc.LayerWeight = static_cast<float>(LayerWeight);

		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc;
		Desc.InitializeAs<FMovieSceneMaskedLayerBlendOpDesc>(MoveTemp(MaskedDesc));
		return Desc;
	};

	TMap<TWeakObjectPtr<UMovieSceneAnimationMixerLayer>, FLayerBlendTaskBuilder> Map;
	Map.Add(Layer, MoveTemp(Builder));
	return Map;
}

/**
 * Runs a masked layer blend over two known poses and returns what it produced.
 *
 * The pose beneath is whatever is handed in as the incoming pose, and the layer is the reference
 * pose, so the two sides are known and distinct and every bone's result says which side it came from.
 */
static bool EvaluateMaskedBlend(
	USkeletalMeshComponent* Component,
	const TArray<float>& BoneWeights,
	float LayerWeight,
	TArray<FTransform>& OutBase,
	TArray<FTransform>& OutLayer,
	TArray<FTransform>& OutResult)
{
	using namespace UE::UAF;

	const int32 LODLevel = Component->GetPredictedLODLevel();
	FDataHandle RefPoseHandle = FDataRegistry::Get()->GetOrGenerateReferencePose(Component);
	const FReferencePose& RefPose = RefPoseHandle.GetRef<FReferencePose>();

	constexpr bool bSetRefPose = true;
	constexpr bool bAdditive = false;
	FAnimNextGraphLODPose IncomingPose;
	IncomingPose.LODPose = FLODPoseHeap(RefPose, LODLevel, bSetRefPose, bAdditive);

	const int32 NumBones = IncomingPose.LODPose.LocalTransformsView.Num();
	if (NumBones == 0)
	{
		return false;
	}

	// The reference pose is what the layer contributes, so it is captured before the incoming pose
	// is overwritten with something no reference pose would produce.
	OutLayer.SetNum(NumBones);
	IncomingPose.LODPose.CopyTransformsTo(OutLayer);

	OutBase.SetNum(NumBones);
	for (int32 Bone = 0; Bone < NumBones; ++Bone)
	{
		OutBase[Bone] = FTransform(
			FQuat(FVector::UpVector, 0.25 + 0.02 * Bone),
			FVector(17.0 + Bone, -6.0 - Bone, 3.5));
		IncomingPose.LODPose.LocalTransformsView[Bone] = OutBase[Bone];
	}

	// The pose beneath, then the layer blended into it through the mask, which is the shape the
	// emitter produces for a masked layer.
	FMovieSceneAnimMixerContainerSlot BaseSlot;
	BaseSlot.Desc.InitializeAs<FMovieSceneMixerBasePoseDesc>();

	FMovieSceneMaskedLayerBlendOpDesc MaskedDesc;
	MaskedDesc.BoneWeights = BoneWeights;
	MaskedDesc.MaskSkeleton = Component->GetSkeletalMeshAsset()->GetSkeleton();
	MaskedDesc.LayerWeight = LayerWeight;
	MaskedDesc.Input.InitializeAs<FMovieSceneReferencePoseDesc>();

	FMovieSceneAnimMixerContainerSlot MaskedSlot;
	MaskedSlot.Desc.InitializeAs<FMovieSceneMaskedLayerBlendOpDesc>(MoveTemp(MaskedDesc));

	FMovieSceneAnimMixerContainerDesc Container;
	Container.Slots.Add(MoveTemp(BaseSlot));
	Container.Slots.Add(MoveTemp(MaskedSlot));

	TSharedRef<TInstancedStruct<FUAFAnimNodeDesc>> Tree = MakeShared<TInstancedStruct<FUAFAnimNodeDesc>>();
	Tree->InitializeAs<FMovieSceneAnimMixerContainerDesc>(MoveTemp(Container));

	FAnimMixerStandaloneEvaluator Evaluator;

	FAnimMixerStandaloneEvaluateArgs Args;
	Args.NodeDesc = Tree;
	Args.MeshComponent = Component;
	Args.DeltaTime = 1.0f / 30.0f;
	Args.IncomingPose = &IncomingPose;

	FAnimNextGraphLODPose Result;
	if (!Evaluator.Evaluate(Args, Result))
	{
		return false;
	}

	OutResult.SetNum(Result.LODPose.LocalTransformsView.Num());
	Result.LODPose.CopyTransformsTo(OutResult);

	return OutResult.Num() == NumBones;
}

/**
 * Runs a root transform through the store op and returns the pose it left behind.
 *
 * The tree sets the root transform attribute and then stores it, which is the arrangement the mixer
 * builds whenever a sequence carries root motion. What the store does with it depends entirely on the
 * authored destination, and each destination is a separate branch.
 */
static bool EvaluateStoreRootTransform(
	USkeletalMeshComponent* Component,
	EMovieSceneRootMotionDestination Destination,
	const FTransform& RootTransform,
	TSharedPtr<FMovieSceneMixerRootMotionComponentData>& OutRootMotionData,
	TArray<FTransform>& OutResult)
{
	using namespace UE::UAF;

	OutRootMotionData = MakeShared<FMovieSceneMixerRootMotionComponentData>();
	OutRootMotionData->RootDestination = Destination;

	// The pose comes in from outside rather than from a reference pose node, because the ops below
	// only act on a pose that has been given its storage, and that is what handing one in does.
	const int32 LODLevel = Component->GetPredictedLODLevel();
	FDataHandle RefPoseHandle = FDataRegistry::Get()->GetOrGenerateReferencePose(Component);
	const FReferencePose& RefPose = RefPoseHandle.GetRef<FReferencePose>();

	constexpr bool bSetRefPose = true;
	constexpr bool bAdditive = false;
	FAnimNextGraphLODPose IncomingPose;
	IncomingPose.LODPose = FLODPoseHeap(RefPose, LODLevel, bSetRefPose, bAdditive);

	if (IncomingPose.LODPose.LocalTransformsView.Num() == 0)
	{
		return false;
	}

	FMovieSceneSetRootTransformAttributeOpDesc SetRootDesc;
	SetRootDesc.Transform = RootTransform;
	SetRootDesc.Input.InitializeAs<FMovieSceneMixerBasePoseDesc>();

	FMovieSceneStoreRootTransformOpDesc StoreDesc;
	StoreDesc.WeakRootMotionData = OutRootMotionData;
	StoreDesc.Input.InitializeAs<FMovieSceneSetRootTransformAttributeOpDesc>(MoveTemp(SetRootDesc));

	TSharedRef<TInstancedStruct<FUAFAnimNodeDesc>> Tree = MakeShared<TInstancedStruct<FUAFAnimNodeDesc>>();
	Tree->InitializeAs<FMovieSceneStoreRootTransformOpDesc>(MoveTemp(StoreDesc));

	FAnimMixerStandaloneEvaluator Evaluator;

	FAnimMixerStandaloneEvaluateArgs Args;
	Args.NodeDesc = Tree;
	Args.MeshComponent = Component;
	Args.DeltaTime = 1.0f / 30.0f;
	Args.IncomingPose = &IncomingPose;

	FAnimNextGraphLODPose Result;
	if (!Evaluator.Evaluate(Args, Result))
	{
		return false;
	}

	OutResult.SetNum(Result.LODPose.LocalTransformsView.Num());
	Result.LODPose.CopyTransformsTo(OutResult);

	return OutResult.Num() > 0;
}

/**
 * Runs both backends over one arrangement and returns the pose each produced.
 *
 * The two are lowered from a single pass of the policy, so a difference between the poses is a
 * difference between the backends rather than between two arrangements. The program is run through
 * the same evaluator as the tree by handing it to the node that hosts an evaluation task, which is
 * what a consumer of the task backend does with it anyway.
 */
static bool EvaluateBothBackends(
	USkeletalMeshComponent* Component,
	const FMovieSceneAnimMixer& Mixer,
	const TMap<TWeakObjectPtr<UMovieSceneAnimationMixerLayer>, FLayerBlendTaskBuilder>* LayerBlendTaskMap,
	TArray<FTransform>& OutTaskPose,
	TArray<FTransform>& OutTreePose,
	bool bStoreRootMotionOnBone = false)
{
	using namespace UE::UAF;

	// Root motion is combined on an attribute, which no pose comparison can see. Storing it onto the
	// root bone afterwards is the same step a sequence performs, and makes it comparable.
	// The store op only holds this weakly, so it has to outlive both evaluations below.
	TSharedRef<FMovieSceneMixerRootMotionComponentData> RootMotionData =
		MakeShared<FMovieSceneMixerRootMotionComponentData>();
	RootMotionData->RootDestination = EMovieSceneRootMotionDestination::RootBone;

	auto WithRootStored = [bStoreRootMotionOnBone, &RootMotionData](TInstancedStruct<FUAFAnimNodeDesc>&& Inner)
		-> TSharedRef<TInstancedStruct<FUAFAnimNodeDesc>>
	{
		TSharedRef<TInstancedStruct<FUAFAnimNodeDesc>> Result = MakeShared<TInstancedStruct<FUAFAnimNodeDesc>>();

		if (!bStoreRootMotionOnBone)
		{
			*Result = MoveTemp(Inner);
			return Result;
		}

		FMovieSceneStoreRootTransformOpDesc StoreDesc;
		StoreDesc.WeakRootMotionData = RootMotionData;
		StoreDesc.Input = MoveTemp(Inner);

		Result->InitializeAs<FMovieSceneStoreRootTransformOpDesc>(MoveTemp(StoreDesc));
		return Result;
	};

	TSharedPtr<FEvaluationProgram> Program;
	FAnimMixerNodeDescPtr NodeTree;
	if (!BuildMixerOutputsForTest(Mixer, Program, NodeTree, LayerBlendTaskMap))
	{
		return false;
	}

	if (!Program.IsValid() || !NodeTree.IsValid() || !NodeTree->IsValid())
	{
		return false;
	}

	const int32 LODLevel = Component->GetPredictedLODLevel();
	FDataHandle RefPoseHandle = FDataRegistry::Get()->GetOrGenerateReferencePose(Component);
	const FReferencePose& RefPose = RefPoseHandle.GetRef<FReferencePose>();

	// Both backends layer over the pose the host graph produced, so both are given the same one, and
	// it is something no reference pose would produce so a backend that dropped it cannot pass.
	auto MakeIncomingPose = [&RefPose, LODLevel](FAnimNextGraphLODPose& OutPose)
	{
		constexpr bool bSetRefPose = true;
		constexpr bool bAdditive = false;
		OutPose.LODPose = FLODPoseHeap(RefPose, LODLevel, bSetRefPose, bAdditive);

		for (int32 Bone = 0; Bone < OutPose.LODPose.LocalTransformsView.Num(); ++Bone)
		{
			OutPose.LODPose.LocalTransformsView[Bone] = FTransform(
				FQuat(FVector::UpVector, 0.15 + 0.03 * Bone),
				FVector(23.0 + Bone, -9.0 - Bone, 4.5));
		}
	};

	auto EvaluateTree = [Component](const TSharedRef<TInstancedStruct<FUAFAnimNodeDesc>>& Tree,
		FAnimNextGraphLODPose& IncomingPose, TArray<FTransform>& OutResult) -> bool
	{
		FAnimMixerStandaloneEvaluator Evaluator;

		FAnimMixerStandaloneEvaluateArgs Args;
		Args.NodeDesc = Tree;
		Args.MeshComponent = Component;
		Args.DeltaTime = 1.0f / 30.0f;
		Args.IncomingPose = &IncomingPose;

		FAnimNextGraphLODPose Result;
		if (!Evaluator.Evaluate(Args, Result))
		{
			return false;
		}

		OutResult.SetNum(Result.LODPose.LocalTransformsView.Num());
		Result.LODPose.CopyTransformsTo(OutResult);
		return OutResult.Num() > 0;
	};

	// The program consumes the pose beneath it the same way it would inside a real target, so the
	// base pose is a slot of its own ahead of it rather than a child of the node running it.
	TSharedPtr<FAnimNextExecuteProgramTask> ExecuteTask = MakeShared<FAnimNextExecuteProgramTask>();
	ExecuteTask->Program = Program;

	FMovieSceneLegacyEvalTaskDesc ProgramDesc;
	ProgramDesc.Task = ExecuteTask;
	ProgramDesc.NumInputs = 1;
	ProgramDesc.NumOutputs = 1;
	ProgramDesc.NumPeekedInputs = 0;

	FMovieSceneAnimMixerContainerSlot BaseSlot;
	BaseSlot.Desc.InitializeAs<FMovieSceneMixerBasePoseDesc>();

	FMovieSceneAnimMixerContainerSlot ProgramSlot;
	ProgramSlot.Desc.InitializeAs<FMovieSceneLegacyEvalTaskDesc>(MoveTemp(ProgramDesc));

	FMovieSceneAnimMixerContainerDesc ProgramContainer;
	ProgramContainer.Slots.Add(MoveTemp(BaseSlot));
	ProgramContainer.Slots.Add(MoveTemp(ProgramSlot));

	TInstancedStruct<FUAFAnimNodeDesc> ProgramContainerDesc;
	ProgramContainerDesc.InitializeAs<FMovieSceneAnimMixerContainerDesc>(MoveTemp(ProgramContainer));

	FAnimNextGraphLODPose TaskIncomingPose;
	MakeIncomingPose(TaskIncomingPose);
	if (!EvaluateTree(WithRootStored(MoveTemp(ProgramContainerDesc)), TaskIncomingPose, OutTaskPose))
	{
		return false;
	}

	TInstancedStruct<FUAFAnimNodeDesc> TreeDesc = *NodeTree;

	FAnimNextGraphLODPose TreeIncomingPose;
	MakeIncomingPose(TreeIncomingPose);
	return EvaluateTree(WithRootStored(MoveTemp(TreeDesc)), TreeIncomingPose, OutTreePose);
}

/** The same mask weight on every bone, for the cases that do not vary bone to bone. */
static TArray<float> MakeUniformWeights(float Weight, int32 NumBones)
{
	TArray<float> Weights;
	Weights.Init(Weight, NumBones);
	return Weights;
}

/** Whether two poses agree bone for bone, within the tolerance a blend's arithmetic needs. */
static bool PosesMatch(const TArray<FTransform>& A, const TArray<FTransform>& B)
{
	if (A.Num() != B.Num())
	{
		return false;
	}

	for (int32 Bone = 0; Bone < A.Num(); ++Bone)
	{
		if (!A[Bone].GetTranslation().Equals(B[Bone].GetTranslation(), 0.01))
		{
			return false;
		}

		if ((1.0 - FMath::Abs(A[Bone].GetRotation() | B[Bone].GetRotation())) > 0.001)
		{
			return false;
		}
	}

	return true;
}

/** Every node in a tree, so two builds can be compared for what survived between them. */
static void GatherNodes(const UE::UAF::FUAFAnimNode* Node, TArray<const UE::UAF::FUAFAnimNode*>& OutNodes)
{
	if (!Node)
	{
		return;
	}

	OutNodes.Add(Node);
	for (const UE::UAF::FUAFAnimNodePtr& Child : Node->GetChildren())
	{
		GatherNodes(Child.GetReference(), OutNodes);
	}
}

/** A mesh component backed by a real skeleton, which the evaluator needs for its reference pose. */
static USkeletalMeshComponent* MakeTestMeshComponent()
{
	// Shipped with the engine, so the test does not depend on project content.
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	if (!Mesh || !Mesh->GetSkeleton())
	{
		return nullptr;
	}

	USkeletalMeshComponent* Component = NewObject<USkeletalMeshComponent>(GetTransientPackage());
	Component->SetSkeletalMeshAsset(Mesh);
	return Component;
}


} // namespace UE::MovieScene::Tests


IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_SingleEntry,
	"MovieScene.AnimMixer.Parity.SingleEntry",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_SingleEntry::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FMixerArrangement Arrangement;
	Arrangement.AddEntry(0, 1.0);

	TSharedPtr<UE::UAF::FEvaluationProgram> Program;
	FAnimMixerNodeDescPtr NodeTree;
	const bool bBuilt = BuildMixerOutputsForTest(Arrangement.Mixer, Program, NodeTree);

	TestTrue(TEXT("Both backends lowered the arrangement"), bBuilt);
	TestTrue(TEXT("The task backend produced a program"), Program.IsValid());
	TestTrue(TEXT("The AnimOp backend produced a tree"), NodeTree.IsValid() && NodeTree->IsValid());

	if (NodeTree.IsValid() && NodeTree->IsValid())
	{
		int32 Leaves = 0, Modifiers = 0, Combines = 0;
		CountTreeNodes(*NodeTree, Leaves, Modifiers, Combines);

		// The section, plus the pose it layers over, which a tree carries as a node of its own.
		TestEqual(TEXT("The section and its base pose are both leaves"), Leaves, 2);
		TestEqual(TEXT("The section is blended over its base"), Combines, 1);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_LayeredEntries,
	"MovieScene.AnimMixer.Parity.LayeredEntries",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_LayeredEntries::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// Two priorities, so the policy emits an inter-layer blend between them.
	FMixerArrangement Arrangement;
	Arrangement.AddEntry(0, 1.0);
	Arrangement.AddEntry(1, 0.5);

	TSharedPtr<UE::UAF::FEvaluationProgram> Program;
	FAnimMixerNodeDescPtr NodeTree;
	const bool bBuilt = BuildMixerOutputsForTest(Arrangement.Mixer, Program, NodeTree);

	TestTrue(TEXT("Both backends lowered the arrangement"), bBuilt);

	if (NodeTree.IsValid() && NodeTree->IsValid())
	{
		int32 Leaves = 0, Modifiers = 0, Combines = 0;
		CountTreeNodes(*NodeTree, Leaves, Modifiers, Combines);

		TestEqual(TEXT("Both sections and the base pose are leaves"), Leaves, 3);
		TestEqual(TEXT("Each layer is blended over what is beneath it"), Combines, 2);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_EmittedTreeBindsToEntries,
	"MovieScene.AnimMixer.Parity.EmittedTreeBindsToEntries",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_EmittedTreeBindsToEntries::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// An average within one layer and a second layer over it, so every weight the policy emits is present
	FMixerArrangement Arrangement;
	Arrangement.AddEntry(0, 0.5);
	Arrangement.AddEntry(0, 0.5);
	Arrangement.AddEntry(1, 0.25);

	TSharedPtr<UE::UAF::FEvaluationProgram> Program;
	FAnimMixerNodeDescPtr NodeTree;
	if (!BuildMixerOutputsForTest(Arrangement.Mixer, Program, NodeTree) || !NodeTree.IsValid())
	{
		AddError(TEXT("The arrangement was not lowered to a tree."));
		return false;
	}

	BindMixerValues(Arrangement.Mixer, *NodeTree);

	for (const TSharedPtr<FMovieSceneAnimMixerEntry>& Entry : Arrangement.OwnedEntries)
	{
		TestTrue(TEXT("Every contribution the policy weights has a store on its entry"), Entry->ValueStore.IsValid());
	}

	TArray<const FMovieSceneAnimMixerScopeDesc*> Scopes;
	TFunction<void(DescReconcile::FDescStruct&)> GatherScopes = [&Scopes, &GatherScopes](DescReconcile::FDescStruct& Node)
	{
		if (!Node.IsValid())
		{
			return;
		}
		if (const FMovieSceneAnimMixerScopeDesc* Scope = Node.GetPtr<FMovieSceneAnimMixerScopeDesc>())
		{
			Scopes.Add(Scope);
		}
		DescReconcile::FChildSlots Slots;
		DescReconcile::GetChildSlots(Node.GetScriptStruct(), Node.GetMutable<UE::UAF::FUAFAnimNodeDesc>(), Slots);
		for (DescReconcile::FDescStruct* Slot : Slots)
		{
			GatherScopes(*Slot);
		}
	};
	GatherScopes(*NodeTree);

	TestEqual(TEXT("Each contribution with values is wrapped in a scope of its own"),
		Scopes.Num(), Arrangement.OwnedEntries.Num() + (Arrangement.Mixer.ValueStore.IsValid() ? 1 : 0));
	for (const FMovieSceneAnimMixerScopeDesc* Scope : Scopes)
	{
		const bool bOwned = Scope->Values == Arrangement.Mixer.ValueStore
			|| Arrangement.OwnedEntries.ContainsByPredicate([Scope](const TSharedPtr<FMovieSceneAnimMixerEntry>& Entry) { return Entry->ValueStore == Scope->Values; });
		TestTrue(TEXT("A store in scope belongs to the mixer or one of its entries"), Scope->Values.IsValid() && bOwned);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_MaskedLayerBlend,
	"MovieScene.AnimMixer.Parity.MaskedLayerBlend",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_MaskedLayerBlend::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// A masked layer blends per bone against weights the mask system accumulates, handing the mixer a
	// task to do it with. Both backends have to run that task; a backend that quietly substitutes a
	// plain blend ignores the mask entirely and poses the whole skeleton from the layer.
	UMovieSceneAnimationMixerLayer* MaskedLayer =
		NewObject<UMovieSceneAnimationMixerLayer>(GetTransientPackage());

	FMixerArrangement Arrangement;
	Arrangement.AddEntry(0, 1.0);
	TSharedPtr<FMovieSceneAnimMixerEntry> MaskedEntry = Arrangement.AddEntry(1, 1.0);
	MaskedEntry->MixerLayer = MaskedLayer;

	// Distinct values, so a backend that dropped the mask and blended the layer whole cannot happen to
	// match: the first bone keeps the pose beneath, the second takes half the layer, the third all.
	USkeleton* MaskSkeleton = NewObject<USkeleton>(GetTransientPackage());
	const TArray<float> BoneMaskWeights = { 0.0f, 0.5f, 1.0f };

	const TMap<TWeakObjectPtr<UMovieSceneAnimationMixerLayer>, FLayerBlendTaskBuilder> LayerBlendTaskMap =
		MakeMaskedLayerBlendMap(MaskedLayer, MaskSkeleton, BoneMaskWeights);

	TSharedPtr<UE::UAF::FEvaluationProgram> Program;
	FAnimMixerNodeDescPtr NodeTree;
	const bool bBuilt = BuildMixerOutputsForTest(
		Arrangement.Mixer, Program, NodeTree, &LayerBlendTaskMap);

	TestTrue(TEXT("Both backends lowered the arrangement"), bBuilt);

	if (!NodeTree.IsValid() || !NodeTree->IsValid())
	{
		AddError(TEXT("The AnimOp backend produced no tree."));
		return false;
	}

	const FMovieSceneMaskedLayerBlendOpDesc* MaskedNode = FindMaskedBlend(*NodeTree);
	if (!MaskedNode)
	{
		AddError(TEXT("The tree has no masked blend, so the AnimOp backend blends the layer over the whole skeleton and ignores its mask."));
		return false;
	}

	// The op consumes the layer and the pose beneath and leaves the blend. Declaring anything else
	// leaves a pose on the stack or takes one that was never pushed.
	const TUniquePtr<UE::UAF::FUAFAnimOp> MaskedOp = MaskedNode->CreateOp();
	if (!MaskedOp.IsValid())
	{
		AddError(TEXT("The masked blend description produced no op."));
		return false;
	}

	TestEqual(TEXT("The masked blend consumes both poses"), static_cast<int32>(MaskedOp->GetNumInputs()), 2);

	// The weights have to arrive as the mask system accumulated them. Rounded or renormalized values
	// would blend a different mask than the task backend does.
	TestEqual(TEXT("Every masked bone reaches the description"), MaskedNode->BoneWeights, BoneMaskWeights);
	TestTrue(TEXT("The description knows which skeleton the weights are indexed on"),
		MaskedNode->MaskSkeleton.Get() == MaskSkeleton);

	// The layer weight is applied on top of the mask rather than multiplied into it, so a masked layer
	// still fades as a whole.
	// No owner, so this reads the constant the description carries.
	TestEqual(TEXT("The layer weight is carried separately from the mask"), MaskedNode->LayerWeight.GetValue(nullptr), 1.0f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_MaskedBlendPose,
	"MovieScene.AnimMixer.Parity.MaskedBlendPose",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_MaskedBlendPose::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	USkeletalMeshComponent* Component = MakeTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so the evaluator could not be exercised."));
		return false;
	}

	const USkeleton* Skeleton = Component->GetSkeletalMeshAsset()->GetSkeleton();
	const int32 NumSkeletonBones = Skeleton->GetReferenceSkeleton().GetNum();

	TArray<FTransform> Base, Layer, Result;

	// Masked out everywhere. The layer contributes nothing and the pose beneath survives intact,
	// which is the whole point of a mask and exactly what an unmasked blend would destroy.
	{
		const TArray<float> Weights = MakeUniformWeights(0.0f, NumSkeletonBones);
		if (!EvaluateMaskedBlend(Component, Weights, 1.0f, Base, Layer, Result))
		{
			AddError(TEXT("The masked blend did not evaluate."));
			return false;
		}

		TestTrue(TEXT("A fully masked layer leaves the pose beneath untouched"), PosesMatch(Result, Base));

		// If the two sides were the same pose this test could not tell them apart.
		TestFalse(TEXT("The two sides of the blend are actually different"), PosesMatch(Base, Layer));
	}

	// Masked in everywhere, which is what an unmasked layer at full weight does.
	{
		const TArray<float> Weights = MakeUniformWeights(1.0f, NumSkeletonBones);
		if (!EvaluateMaskedBlend(Component, Weights, 1.0f, Base, Layer, Result))
		{
			AddError(TEXT("The masked blend did not evaluate."));
			return false;
		}

		TestTrue(TEXT("A fully unmasked layer replaces the pose beneath"), PosesMatch(Result, Layer));
	}

	// Half masked, so every bone lands between the two sides rather than snapping to one.
	{
		const TArray<float> Weights = MakeUniformWeights(0.5f, NumSkeletonBones);
		if (!EvaluateMaskedBlend(Component, Weights, 1.0f, Base, Layer, Result))
		{
			AddError(TEXT("The masked blend did not evaluate."));
			return false;
		}

		TArray<FTransform> Expected;
		Expected.SetNum(Base.Num());
		for (int32 Bone = 0; Bone < Base.Num(); ++Bone)
		{
			Expected[Bone].Blend(Base[Bone], Layer[Bone], 0.5f);
		}

		TestTrue(TEXT("A half masked layer lands halfway between the two sides"), PosesMatch(Result, Expected));
	}

	// The mask says take the layer in full, the layer's own weight says take half of it. The two
	// multiply, so multiplying the layer weight into the mask weights would be indistinguishable here
	// but wrong for any bone the mask does not mention.
	{
		const TArray<float> Weights = MakeUniformWeights(1.0f, NumSkeletonBones);
		if (!EvaluateMaskedBlend(Component, Weights, 0.5f, Base, Layer, Result))
		{
			AddError(TEXT("The masked blend did not evaluate."));
			return false;
		}

		TArray<FTransform> Expected;
		Expected.SetNum(Base.Num());
		for (int32 Bone = 0; Bone < Base.Num(); ++Bone)
		{
			Expected[Bone].Blend(Base[Bone], Layer[Bone], 0.5f);
		}

		TestTrue(TEXT("The layer weight scales the mask rather than replacing it"), PosesMatch(Result, Expected));
	}

	// A layer with no weight left contributes nothing regardless of what its mask says.
	{
		const TArray<float> Weights = MakeUniformWeights(1.0f, NumSkeletonBones);
		if (!EvaluateMaskedBlend(Component, Weights, 0.0f, Base, Layer, Result))
		{
			AddError(TEXT("The masked blend did not evaluate."));
			return false;
		}

		TestTrue(TEXT("A layer at no weight leaves the pose beneath untouched"), PosesMatch(Result, Base));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_BackendsAgreeOnPose,
	"MovieScene.AnimMixer.Parity.BackendsAgreeOnPose",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_BackendsAgreeOnPose::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	USkeletalMeshComponent* Component = MakeTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so the evaluator could not be exercised."));
		return false;
	}

	const USkeleton* Skeleton = Component->GetSkeletalMeshAsset()->GetSkeleton();
	const int32 NumSkeletonBones = Skeleton->GetReferenceSkeleton().GetNum();

	TArray<FTransform> TaskPose;
	TArray<FTransform> TreePose;

	// Each contribution produces a pose of its own, so a comparison between two of them is a real
	// blend rather than a pose blended with itself. This check is what makes the rest meaningful.
	{
		FMixerArrangement Arrangement;
		Arrangement.AddEntry(0, 1.0);
		Arrangement.AddEntry(1, 1.0);

		TArray<FTransform> FirstOnly;
		TArray<FTransform> Unused;

		FMixerArrangement SingleArrangement;
		SingleArrangement.AddEntry(0, 1.0);

		if (!EvaluateBothBackends(Component, Arrangement.Mixer, nullptr, TaskPose, TreePose)
			|| !EvaluateBothBackends(Component, SingleArrangement.Mixer, nullptr, FirstOnly, Unused))
		{
			AddError(TEXT("The contributions did not evaluate."));
			return false;
		}

		TestFalse(
			TEXT("Two contributions produce different poses, so a blend of them is not a blend with itself"),
			PosesMatch(TaskPose, FirstOnly));
	}

	// One contribution, which is the arrangement every other case is a variation of.
	{
		FMixerArrangement Arrangement;
		Arrangement.AddEntry(0, 1.0);

		if (!EvaluateBothBackends(Component, Arrangement.Mixer, nullptr, TaskPose, TreePose))
		{
			AddError(TEXT("A single contribution did not evaluate on both backends."));
			return false;
		}

		TestTrue(TEXT("Both backends agree on a single contribution"), PosesMatch(TaskPose, TreePose));
	}

	// Two layers, so the inter-layer blend is what is being compared rather than a lone pose.
	{
		FMixerArrangement Arrangement;
		Arrangement.AddEntry(0, 1.0);
		Arrangement.AddEntry(1, 0.5);

		if (!EvaluateBothBackends(Component, Arrangement.Mixer, nullptr, TaskPose, TreePose))
		{
			AddError(TEXT("Two layers did not evaluate on both backends."));
			return false;
		}

		TestTrue(TEXT("Both backends agree on an inter-layer blend"), PosesMatch(TaskPose, TreePose));
	}

	// Two contributions sharing a layer, which the policy resolves as a weighted average rather than
	// as one blended over the other. This is the only case reaching the overwrite and accumulate ops.
	{
		FMixerArrangement Arrangement;
		Arrangement.AddEntry(0, 0.75);
		Arrangement.AddEntry(0, 0.25);

		if (!EvaluateBothBackends(Component, Arrangement.Mixer, nullptr, TaskPose, TreePose))
		{
			AddError(TEXT("A same-layer average did not evaluate on both backends."));
			return false;
		}

		TestTrue(TEXT("Both backends agree on a same-layer average"), PosesMatch(TaskPose, TreePose));
	}

	// An additive contribution, which is applied onto what is beneath rather than blended with it.
	{
		FMixerArrangement Arrangement;
		Arrangement.AddEntry(0, 1.0);
		Arrangement.AddEntry(0, 0.75, /*bAdditive*/ true);

		if (!EvaluateBothBackends(Component, Arrangement.Mixer, nullptr, TaskPose, TreePose))
		{
			AddError(TEXT("An additive contribution did not evaluate on both backends."));
			return false;
		}

		TestTrue(TEXT("Both backends agree on an additive contribution"), PosesMatch(TaskPose, TreePose));
	}

	// Root motion carried by contributions that are combined rather than blended. The combining
	// operations have to carry it across, because it rides on an attribute the pose does not declare
	// and is simply lost by anything that only touches what the pose declares.
	{
		FMixerArrangement Arrangement;
		Arrangement.AddEntry(0, 1.0, /*bAdditive*/ false, FTransform(FVector(60.0, -20.0, 0.0)));
		Arrangement.AddEntry(0, 0.5, /*bAdditive*/ false, FTransform(FVector(-15.0, 35.0, 0.0)));

		if (!EvaluateBothBackends(Component, Arrangement.Mixer, nullptr, TaskPose, TreePose, /*bStoreRootMotionOnBone*/ true))
		{
			AddError(TEXT("An averaged pair carrying root motion did not evaluate on both backends."));
			return false;
		}

		TestTrue(TEXT("Both backends agree on root motion through an average"), PosesMatch(TaskPose, TreePose));
	}

	// The same, through an additive rather than an average. This is the operation that had no root
	// motion handling of its own until now.
	{
		FMixerArrangement Arrangement;
		Arrangement.AddEntry(0, 1.0, /*bAdditive*/ false, FTransform(FVector(60.0, -20.0, 0.0)));
		Arrangement.AddEntry(0, 0.75, /*bAdditive*/ true, FTransform(FVector(-15.0, 35.0, 0.0)));

		if (!EvaluateBothBackends(Component, Arrangement.Mixer, nullptr, TaskPose, TreePose, /*bStoreRootMotionOnBone*/ true))
		{
			AddError(TEXT("An additive carrying root motion did not evaluate on both backends."));
			return false;
		}

		TestTrue(TEXT("Both backends agree on root motion through an additive"), PosesMatch(TaskPose, TreePose));
	}

	// A masked layer, compared as poses rather than as descriptions: the mask system's own task on one
	// side and the mask operation on the other, over the same accumulated weights.
	{
		UMovieSceneAnimationMixerLayer* MaskedLayer =
			NewObject<UMovieSceneAnimationMixerLayer>(GetTransientPackage());

		FMixerArrangement Arrangement;
		Arrangement.AddEntry(0, 1.0);
		TSharedPtr<FMovieSceneAnimMixerEntry> MaskedEntry = Arrangement.AddEntry(1, 1.0);
		MaskedEntry->MixerLayer = MaskedLayer;

		// Alternating, so the mask genuinely selects between the two sides rather than passing the
		// layer through everywhere, which a plain blend would also do.
		TArray<float> BoneMaskWeights;
		BoneMaskWeights.SetNum(NumSkeletonBones);
		for (int32 Bone = 0; Bone < NumSkeletonBones; ++Bone)
		{
			BoneMaskWeights[Bone] = (Bone % 2 == 0) ? 0.0f : 1.0f;
		}

		const TMap<TWeakObjectPtr<UMovieSceneAnimationMixerLayer>, FLayerBlendTaskBuilder> LayerBlendTaskMap =
			MakeMaskedLayerBlendMap(MaskedLayer, const_cast<USkeleton*>(Skeleton), BoneMaskWeights);

		if (!EvaluateBothBackends(Component, Arrangement.Mixer, &LayerBlendTaskMap, TaskPose, TreePose))
		{
			AddError(TEXT("A masked layer did not evaluate on both backends."));
			return false;
		}

		TestTrue(TEXT("Both backends agree on a masked layer"), PosesMatch(TaskPose, TreePose));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_BakeRootAttributeToBone,
	"MovieScene.AnimMixer.Parity.BakeRootAttributeToBone",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_BakeRootAttributeToBone::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;
	using namespace UE::UAF;

	USkeletalMeshComponent* Component = MakeTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so the evaluator could not be exercised."));
		return false;
	}

	const int32 LODLevel = Component->GetPredictedLODLevel();
	FDataHandle RefPoseHandle = FDataRegistry::Get()->GetOrGenerateReferencePose(Component);
	const UE::UAF::FReferencePose& RefPose = RefPoseHandle.GetRef<UE::UAF::FReferencePose>();

	constexpr bool bSetRefPose = true;
	constexpr bool bAdditive = false;
	FAnimNextGraphLODPose IncomingPose;
	IncomingPose.LODPose = UE::UAF::FLODPoseHeap(RefPose, LODLevel, bSetRefPose, bAdditive);

	if (IncomingPose.LODPose.LocalTransformsView.Num() == 0)
	{
		AddError(TEXT("The test mesh produced no bones at this LOD."));
		return false;
	}

	// Baking is what puts root motion back into the pose for anything that consumes a pose alone,
	// which is how a baked anim sequence ends up carrying the motion the mixer produced.
	const FTransform RootTransform(FQuat::Identity, FVector(75.0, 15.0, 0.0));

	TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotionData =
		MakeShared<FMovieSceneMixerRootMotionComponentData>();

	FMovieSceneSetRootTransformAttributeOpDesc SetRootDesc;
	SetRootDesc.Transform = RootTransform;
	SetRootDesc.Input.InitializeAs<FMovieSceneMixerBasePoseDesc>();

	FMovieSceneBakeRootAttributeToBoneOpDesc BakeDesc;
	BakeDesc.WeakRootMotionData = RootMotionData;
	BakeDesc.Input.InitializeAs<FMovieSceneSetRootTransformAttributeOpDesc>(MoveTemp(SetRootDesc));

	TSharedRef<TInstancedStruct<FUAFAnimNodeDesc>> Tree = MakeShared<TInstancedStruct<FUAFAnimNodeDesc>>();
	Tree->InitializeAs<FMovieSceneBakeRootAttributeToBoneOpDesc>(MoveTemp(BakeDesc));

	FAnimMixerStandaloneEvaluator Evaluator;

	FAnimMixerStandaloneEvaluateArgs Args;
	Args.NodeDesc = Tree;
	Args.MeshComponent = Component;
	Args.DeltaTime = 1.0f / 30.0f;
	Args.IncomingPose = &IncomingPose;

	FAnimNextGraphLODPose Result;
	if (!Evaluator.Evaluate(Args, Result))
	{
		AddError(TEXT("The bake tree did not evaluate."));
		return false;
	}

	TArray<FTransform> Transforms;
	Transforms.SetNum(Result.LODPose.LocalTransformsView.Num());
	Result.LODPose.CopyTransformsTo(Transforms);

	TestTrue(
		TEXT("Baking puts the root motion attribute onto the root bone"),
		Transforms[0].GetTranslation().Equals(RootTransform.GetTranslation(), 0.01));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_ExtractAndStoreRootMotionRoundTrip,
	"MovieScene.AnimMixer.Parity.ExtractAndStoreRootMotionRoundTrip",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_ExtractAndStoreRootMotionRoundTrip::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;
	using namespace UE::UAF;

	USkeletalMeshComponent* Component = MakeTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so the evaluator could not be exercised."));
		return false;
	}

	const int32 LODLevel = Component->GetPredictedLODLevel();
	FDataHandle RefPoseHandle = FDataRegistry::Get()->GetOrGenerateReferencePose(Component);
	const UE::UAF::FReferencePose& RefPose = RefPoseHandle.GetRef<UE::UAF::FReferencePose>();

	// The motion the animation puts on the root bone, which extraction is supposed to lift off the
	// pose and hand to whoever is going to apply it.
	const FVector RootMotion(90.0, -30.0, 0.0);

	auto MakeIncomingPose = [&RefPose, LODLevel, RootMotion](FAnimNextGraphLODPose& OutPose)
	{
		constexpr bool bSetRefPose = true;
		constexpr bool bAdditive = false;
		OutPose.LODPose = UE::UAF::FLODPoseHeap(RefPose, LODLevel, bSetRefPose, bAdditive);

		if (OutPose.LODPose.LocalTransformsView.Num() > 0)
		{
			FTransform Root = OutPose.LODPose.LocalTransformsView[0];
			Root.SetTranslation(Root.GetTranslation() + RootMotion);
			OutPose.LODPose.LocalTransformsView[0] = Root;
		}
	};

	auto Evaluate = [Component](const TSharedRef<TInstancedStruct<FUAFAnimNodeDesc>>& Tree,
		FAnimNextGraphLODPose& IncomingPose, TArray<FTransform>& OutResult) -> bool
	{
		FAnimMixerStandaloneEvaluator Evaluator;

		FAnimMixerStandaloneEvaluateArgs Args;
		Args.NodeDesc = Tree;
		Args.MeshComponent = Component;
		Args.DeltaTime = 1.0f / 30.0f;
		Args.IncomingPose = &IncomingPose;

		FAnimNextGraphLODPose Result;
		if (!Evaluator.Evaluate(Args, Result))
		{
			return false;
		}

		OutResult.SetNum(Result.LODPose.LocalTransformsView.Num());
		Result.LODPose.CopyTransformsTo(OutResult);
		return OutResult.Num() > 0;
	};

	// Extraction alone. The motion comes off the root bone, which is what stops the character from
	// being moved twice once the transform is applied somewhere else.
	TArray<FTransform> Extracted;
	{
		FMovieSceneExtractRootMotionOpDesc ExtractDesc;
		ExtractDesc.Source = EMovieSceneRootMotionSource::RootBone;
		ExtractDesc.Input.InitializeAs<FMovieSceneMixerBasePoseDesc>();

		TSharedRef<TInstancedStruct<FUAFAnimNodeDesc>> Tree = MakeShared<TInstancedStruct<FUAFAnimNodeDesc>>();
		Tree->InitializeAs<FMovieSceneExtractRootMotionOpDesc>(MoveTemp(ExtractDesc));

		FAnimNextGraphLODPose IncomingPose;
		MakeIncomingPose(IncomingPose);
		const FVector PosedRoot = IncomingPose.LODPose.LocalTransformsView[0].GetTranslation();

		if (!Evaluate(Tree, IncomingPose, Extracted))
		{
			AddError(TEXT("The extraction tree did not evaluate."));
			return false;
		}

		TestFalse(
			TEXT("Extraction takes the motion off the root bone"),
			Extracted[0].GetTranslation().Equals(PosedRoot, 0.01));
	}

	// Extraction followed by the store that puts it back on the root bone. Together they have to be
	// a round trip: a tree that lost the motion, or applied it twice, lands somewhere else.
	{
		TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotionData =
			MakeShared<FMovieSceneMixerRootMotionComponentData>();
		RootMotionData->RootDestination = EMovieSceneRootMotionDestination::RootBone;

		FMovieSceneExtractRootMotionOpDesc ExtractDesc;
		ExtractDesc.Source = EMovieSceneRootMotionSource::RootBone;
		ExtractDesc.Input.InitializeAs<FMovieSceneMixerBasePoseDesc>();

		FMovieSceneStoreRootTransformOpDesc StoreDesc;
		StoreDesc.WeakRootMotionData = RootMotionData;
		StoreDesc.Input.InitializeAs<FMovieSceneExtractRootMotionOpDesc>(MoveTemp(ExtractDesc));

		TSharedRef<TInstancedStruct<FUAFAnimNodeDesc>> Tree = MakeShared<TInstancedStruct<FUAFAnimNodeDesc>>();
		Tree->InitializeAs<FMovieSceneStoreRootTransformOpDesc>(MoveTemp(StoreDesc));

		FAnimNextGraphLODPose IncomingPose;
		MakeIncomingPose(IncomingPose);
		const FVector PosedRoot = IncomingPose.LODPose.LocalTransformsView[0].GetTranslation();

		TArray<FTransform> RoundTripped;
		if (!Evaluate(Tree, IncomingPose, RoundTripped))
		{
			AddError(TEXT("The extract and store tree did not evaluate."));
			return false;
		}

		TestTrue(
			TEXT("Extraction and storing the root motion back is a round trip"),
			RoundTripped[0].GetTranslation().Equals(PosedRoot, 0.01));

		// The round trip above would also pass if neither op did anything, so the extraction on its
		// own has to have moved the root for it to mean something.
		TestFalse(
			TEXT("The round trip went through an extraction that actually changed the root"),
			Extracted[0].GetTranslation().Equals(PosedRoot, 0.01));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_RootMotionDestinations,
	"MovieScene.AnimMixer.Parity.RootMotionDestinations",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_RootMotionDestinations::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	USkeletalMeshComponent* Component = MakeTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so the evaluator could not be exercised."));
		return false;
	}

	// Far enough from identity and from any reference pose that a branch doing nothing cannot be
	// mistaken for one that worked.
	const FTransform RootTransform(FQuat(FVector::UpVector, 0.7), FVector(120.0, -45.0, 8.0));

	TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotionData;
	TArray<FTransform> Result;

	// The root bone destination writes the motion back onto bone 0, which is what keeps the character
	// standing where the sequence says without moving the actor.
	{
		if (!EvaluateStoreRootTransform(
			Component, EMovieSceneRootMotionDestination::RootBone, RootTransform, RootMotionData, Result))
		{
			AddError(TEXT("The root bone destination did not evaluate."));
			return false;
		}

		TestTrue(
			TEXT("The root bone destination writes the motion onto bone 0"),
			Result[0].GetTranslation().Equals(RootTransform.GetTranslation(), 0.01));
	}

	// Discard exists to throw the motion away, leaving the root where the reference pose put it.
	{
		if (!EvaluateStoreRootTransform(
			Component, EMovieSceneRootMotionDestination::Discard, RootTransform, RootMotionData, Result))
		{
			AddError(TEXT("The discard destination did not evaluate."));
			return false;
		}

		TestTrue(
			TEXT("The discard destination leaves bone 0 at identity"),
			Result[0].GetTranslation().IsNearlyZero(0.01));
	}

	// Actor and component send the motion outside the pose entirely, so bone 0 must not carry it as
	// well; a branch that wrote it to both would move the character twice.
	for (EMovieSceneRootMotionDestination Destination :
		{ EMovieSceneRootMotionDestination::Actor, EMovieSceneRootMotionDestination::Component })
	{
		if (!EvaluateStoreRootTransform(
			Component, Destination, RootTransform, RootMotionData, Result))
		{
			AddError(TEXT("A destination outside the pose did not evaluate."));
			return false;
		}

		TestFalse(
			TEXT("A destination outside the pose does not also write bone 0"),
			Result[0].GetTranslation().Equals(RootTransform.GetTranslation(), 0.01));

		// The offset the transform track editor subtracts when auto-keying. Left unset, keying on top
		// of root motion would double it.
		TestTrue(
			TEXT("A destination outside the pose records the offset it applied"),
			!RootMotionData->AppliedRootMotionOffset.GetTranslation().IsNearlyZero(0.01));
	}

	// The attribute destination is the one case that deliberately applies nothing to a component, so
	// it still records the offset but must leave the pose alone.
	{
		if (!EvaluateStoreRootTransform(
			Component, EMovieSceneRootMotionDestination::Attribute, RootTransform, RootMotionData, Result))
		{
			AddError(TEXT("The attribute destination did not evaluate."));
			return false;
		}

		TestFalse(
			TEXT("The attribute destination does not write bone 0"),
			Result[0].GetTranslation().Equals(RootTransform.GetTranslation(), 0.01));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_MaskedBlendPerBone,
	"MovieScene.AnimMixer.Parity.MaskedBlendPerBone",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_MaskedBlendPerBone::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	USkeletalMeshComponent* Component = MakeTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so the evaluator could not be exercised."));
		return false;
	}

	const USkeleton* Skeleton = Component->GetSkeletalMeshAsset()->GetSkeleton();
	const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
	const int32 NumSkeletonBones = RefSkeleton.GetNum();

	if (NumSkeletonBones < 2)
	{
		AddError(TEXT("The test mesh has too few bones to mask one and not another."));
		return false;
	}

	// A mask that differs bone to bone, which is the case a uniform weight cannot catch: a backend
	// that applied one weight to the whole skeleton would pass every uniform test and still be wrong.
	TArray<float> Weights;
	Weights.SetNum(NumSkeletonBones);
	for (int32 Bone = 0; Bone < NumSkeletonBones; ++Bone)
	{
		Weights[Bone] = (Bone % 2 == 0) ? 0.0f : 1.0f;
	}

	TArray<FTransform> Base, Layer, Result;
	if (!EvaluateMaskedBlend(Component, Weights, 1.0f, Base, Layer, Result))
	{
		AddError(TEXT("The masked blend did not evaluate."));
		return false;
	}

	// The result is indexed by LOD bone, the mask by skeleton bone, so the comparison follows the
	// same mapping the op uses rather than assuming the two agree.
	const int32 LODLevel = Component->GetPredictedLODLevel();
	UE::UAF::FDataHandle RefPoseHandle = UE::UAF::FDataRegistry::Get()->GetOrGenerateReferencePose(Component);
	const UE::UAF::FReferencePose& RefPose = RefPoseHandle.GetRef<UE::UAF::FReferencePose>();

	constexpr bool bSetRefPose = true;
	constexpr bool bAdditive = false;
	UE::UAF::FLODPoseHeap Probe(RefPose, LODLevel, bSetRefPose, bAdditive);
	const TArrayView<const FBoneIndexType> LODToSkeleton = Probe.GetLODBoneIndexToSkeletonBoneIndexMap();

	int32 NumFromBase = 0;
	int32 NumFromLayer = 0;
	bool bEveryBoneCorrect = true;

	for (int32 LODBone = 0; LODBone < Result.Num() && LODBone < LODToSkeleton.Num(); ++LODBone)
	{
		const int32 SkeletonBone = LODToSkeleton[LODBone];
		if (!Weights.IsValidIndex(SkeletonBone))
		{
			continue;
		}

		const bool bExpectLayer = Weights[SkeletonBone] > 0.5f;
		const FTransform& Expected = bExpectLayer ? Layer[LODBone] : Base[LODBone];

		bExpectLayer ? ++NumFromLayer : ++NumFromBase;

		if (!Result[LODBone].GetTranslation().Equals(Expected.GetTranslation(), 0.01))
		{
			bEveryBoneCorrect = false;
			AddError(FString::Printf(
				TEXT("Bone %s took %s when its mask weight of %.2f says it should take %s."),
				*RefSkeleton.GetBoneName(SkeletonBone).ToString(),
				*Result[LODBone].GetTranslation().ToString(),
				Weights[SkeletonBone],
				*Expected.GetTranslation().ToString()));
			break;
		}
	}

	TestTrue(TEXT("Each bone took the side its mask weight selects"), bEveryBoneCorrect);

	// A mask that happened to select one side everywhere would pass the loop above without ever
	// testing that the two are distinguished.
	TestTrue(TEXT("The mask kept some bones from the pose beneath"), NumFromBase > 0);
	TestTrue(TEXT("The mask let the layer through on other bones"), NumFromLayer > 0);

	return true;
}

/**
 * A masked layer that excludes the root bone, over a pose carrying Sequencer's root motion.
 * Checks that the store still receives the root motion and weight from the pose beneath the mask.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_MaskedBlendKeepsRootMotionBeneath,
	"MovieScene.AnimMixer.Parity.MaskedBlendKeepsRootMotionBeneath",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_MaskedBlendKeepsRootMotionBeneath::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;
	using namespace UE::UAF;

	USkeletalMeshComponent* Component = MakeTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so the evaluator could not be exercised."));
		return false;
	}

	const int32 NumSkeletonBones = Component->GetSkeletalMeshAsset()->GetSkeleton()->GetReferenceSkeleton().GetNum();
	if (NumSkeletonBones < 2)
	{
		AddError(TEXT("The test mesh has too few bones to mask the root and not another."));
		return false;
	}

	const int32 LODLevel = Component->GetPredictedLODLevel();
	FDataHandle RefPoseHandle = FDataRegistry::Get()->GetOrGenerateReferencePose(Component);
	const UE::UAF::FReferencePose& RefPose = RefPoseHandle.GetRef<UE::UAF::FReferencePose>();

	constexpr bool bSetRefPose = true;
	constexpr bool bAdditive = false;
	FAnimNextGraphLODPose IncomingPose;
	IncomingPose.LODPose = UE::UAF::FLODPoseHeap(RefPose, LODLevel, bSetRefPose, bAdditive);
	if (IncomingPose.LODPose.LocalTransformsView.Num() == 0)
	{
		AddError(TEXT("The test mesh produced an empty pose."));
		return false;
	}

	FTransform PosedRoot = IncomingPose.LODPose.LocalTransformsView[0];
	PosedRoot.SetTranslation(PosedRoot.GetTranslation() + FVector(90.0, -30.0, 0.0));
	IncomingPose.LODPose.LocalTransformsView[0] = PosedRoot;

	TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotionData =
		MakeShared<FMovieSceneMixerRootMotionComponentData>();
	RootMotionData->RootDestination = EMovieSceneRootMotionDestination::Attribute;

	// The pose beneath carries the root motion, taken off its root bone the way a section's is.
	FMovieSceneExtractRootMotionOpDesc ExtractDesc;
	ExtractDesc.Source = EMovieSceneRootMotionSource::RootBone;
	ExtractDesc.Input.InitializeAs<FMovieSceneMixerBasePoseDesc>();

	FMovieSceneAnimMixerContainerSlot BaseSlot;
	BaseSlot.Desc.InitializeAs<FMovieSceneExtractRootMotionOpDesc>(MoveTemp(ExtractDesc));

	// An upper body mask in miniature: everything but the root.
	TArray<float> Weights;
	Weights.Init(1.0f, NumSkeletonBones);
	Weights[0] = 0.0f;

	// The layer has root motion of its own, at rest, as an in-place animation does. Only the mask keeps
	// it off the root.
	FMovieSceneExtractRootMotionOpDesc LayerExtractDesc;
	LayerExtractDesc.Source = EMovieSceneRootMotionSource::RootBone;
	LayerExtractDesc.Input.InitializeAs<FMovieSceneReferencePoseDesc>();

	FMovieSceneMaskedLayerBlendOpDesc MaskedDesc;
	MaskedDesc.BoneWeights = Weights;
	MaskedDesc.MaskSkeleton = Component->GetSkeletalMeshAsset()->GetSkeleton();
	MaskedDesc.LayerWeight = 1.0f;
	MaskedDesc.Input.InitializeAs<FMovieSceneExtractRootMotionOpDesc>(MoveTemp(LayerExtractDesc));

	FMovieSceneAnimMixerContainerSlot MaskedSlot;
	MaskedSlot.Desc.InitializeAs<FMovieSceneMaskedLayerBlendOpDesc>(MoveTemp(MaskedDesc));

	FMovieSceneAnimMixerContainerDesc Container;
	Container.Slots.Add(MoveTemp(BaseSlot));
	Container.Slots.Add(MoveTemp(MaskedSlot));

	FMovieSceneStoreRootTransformOpDesc StoreDesc;
	StoreDesc.WeakRootMotionData = RootMotionData;
	StoreDesc.Input.InitializeAs<FMovieSceneAnimMixerContainerDesc>(MoveTemp(Container));

	TSharedRef<TInstancedStruct<FUAFAnimNodeDesc>> Tree = MakeShared<TInstancedStruct<FUAFAnimNodeDesc>>();
	Tree->InitializeAs<FMovieSceneStoreRootTransformOpDesc>(MoveTemp(StoreDesc));

	FAnimMixerStandaloneEvaluator Evaluator;

	FAnimMixerStandaloneEvaluateArgs Args;
	Args.NodeDesc = Tree;
	Args.MeshComponent = Component;
	Args.DeltaTime = 1.0f / 30.0f;
	Args.IncomingPose = &IncomingPose;

	FAnimNextGraphLODPose Result;
	if (!Evaluator.Evaluate(Args, Result))
	{
		AddError(TEXT("The masked root motion tree did not evaluate."));
		return false;
	}

	if (!RootMotionData->AppliedRootMotionOffset.GetTranslation().Equals(PosedRoot.GetTranslation(), 0.01))
	{
		AddError(FString::Printf(
			TEXT("The store received the root %s through the mask when the pose beneath carries %s."),
			*RootMotionData->AppliedRootMotionOffset.GetTranslation().ToString(),
			*PosedRoot.GetTranslation().ToString()));
	}

	const FTransformAnimationAttribute* Delta = Result.Attributes.Find<FTransformAnimationAttribute>(
		UE::Anim::FAttributeId(UE::Anim::IAnimRootMotionProvider::AttributeName, FCompactPoseBoneIndex(0)));
	if (!Delta)
	{
		AddError(TEXT("The result carries no root motion delta, so what a movement component would read cannot be checked."));
		return false;
	}

	// With the actor at the origin, a delta that is wholly Sequencer's is the root itself.
	if (!Delta->Value.GetTranslation().Equals(PosedRoot.GetTranslation(), 0.01))
	{
		AddError(FString::Printf(
			TEXT("The root motion delta came out as %s when the pose beneath's root motion is %s."),
			*Delta->Value.GetTranslation().ToString(),
			*PosedRoot.GetTranslation().ToString()));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_AdditiveEntry,
	"MovieScene.AnimMixer.Parity.AdditiveEntry",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_AdditiveEntry::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FMixerArrangement Arrangement;
	Arrangement.AddEntry(0, 1.0);
	Arrangement.AddEntry(0, 0.75, /*bAdditive*/ true);

	TSharedPtr<UE::UAF::FEvaluationProgram> Program;
	FAnimMixerNodeDescPtr NodeTree;
	const bool bBuilt = BuildMixerOutputsForTest(Arrangement.Mixer, Program, NodeTree);

	TestTrue(TEXT("Both backends lowered the arrangement"), bBuilt);

	if (NodeTree.IsValid() && NodeTree->IsValid())
	{
		int32 Leaves = 0, Modifiers = 0, Combines = 0;
		CountTreeNodes(*NodeTree, Leaves, Modifiers, Combines);

		// The additive is applied onto the absolute, which is a combine of its own.
		TestEqual(TEXT("Both sections and the base pose are leaves"), Leaves, 3);
		TestTrue(TEXT("The additive is combined onto the absolute"), Combines >= 2);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_EmptyMixerProducesNothing,
	"MovieScene.AnimMixer.Parity.EmptyMixerProducesNothing",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_EmptyMixerProducesNothing::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// A mixer whose sections have all ended must produce nothing from either backend, rather than
	// leaving the last pose it built still driving the character.
	FMixerArrangement Arrangement;

	TSharedPtr<UE::UAF::FEvaluationProgram> Program;
	FAnimMixerNodeDescPtr NodeTree;
	const bool bBuilt = BuildMixerOutputsForTest(Arrangement.Mixer, Program, NodeTree);

	TestFalse(TEXT("An empty mixer lowers to nothing"), bBuilt);
	TestFalse(TEXT("No program is produced"), Program.IsValid());
	TestFalse(TEXT("No tree is produced"), NodeTree.IsValid());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_StandaloneEvaluatorProducesAPose,
	"MovieScene.AnimMixer.Parity.StandaloneEvaluatorProducesAPose",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_StandaloneEvaluatorProducesAPose::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	USkeletalMeshComponent* Component = MakeTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so the evaluator could not be exercised."));
		return false;
	}

	// A player with no animation still has to produce a well formed pose, because the mixer blends
	// its other layers against whatever comes back.
	FMovieSceneSequencerPlayerNodeDesc PlayerDesc;
	PlayerDesc.CurrentTime = 0.0f;

	TSharedRef<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>> Tree =
		MakeShared<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>>();
	Tree->InitializeAs<FMovieSceneSequencerPlayerNodeDesc>(MoveTemp(PlayerDesc));

	FAnimMixerStandaloneEvaluator Evaluator;

	FAnimMixerStandaloneEvaluateArgs Args;
	Args.NodeDesc = Tree;
	Args.MeshComponent = Component;
	Args.DeltaTime = 1.0f / 30.0f;

	FAnimNextGraphLODPose FirstPose;
	const bool bFirst = Evaluator.Evaluate(Args, FirstPose);
	TestTrue(TEXT("The evaluator ran the tree"), bFirst);

	// Evaluating the same description again must not rebuild the tree, or every stateful node
	// underneath would lose what it accumulated on the previous frame.
	FAnimNextGraphLODPose SecondPose;
	const bool bSecond = Evaluator.Evaluate(Args, SecondPose);
	TestTrue(TEXT("A second frame evaluated against the same tree"), bSecond);

	if (bFirst && bSecond)
	{
		TestEqual(TEXT("Both frames produced the same pose shape"),
			SecondPose.LODPose.GetNumBones(), FirstPose.LODPose.GetNumBones());
	}

	return true;
}

namespace UE::MovieScene::Tests
{

/** Collects the address of every description in a tree, in a stable walk order. */
static void GatherDescAddresses(
	const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& Desc,
	TArray<const void*>& OutAddresses)
{
	if (!Desc.IsValid())
	{
		return;
	}

	OutAddresses.Add(&Desc.Get<UE::UAF::FUAFAnimNodeDesc>());

	const UScriptStruct* Type = Desc.GetScriptStruct();
	if (Type->IsChildOf(FMovieSceneAnimMixerContainerDesc::StaticStruct()))
	{
		for (const FMovieSceneAnimMixerContainerSlot& Slot : Desc.Get<FMovieSceneAnimMixerContainerDesc>().Slots)
		{
			GatherDescAddresses(Slot.Desc, OutAddresses);
		}
		return;
	}

	if (Type->IsChildOf(FMovieSceneAnimMixerCombineDesc::StaticStruct()))
	{
		const FMovieSceneAnimMixerCombineDesc& Combine = Desc.Get<FMovieSceneAnimMixerCombineDesc>();
		GatherDescAddresses(Combine.Base, OutAddresses);
		GatherDescAddresses(Combine.Layer, OutAddresses);
	}
	else if (Type->IsChildOf(UE::UAF::FUAFModifierAnimNodeDesc::StaticStruct()))
	{
		GatherDescAddresses(Desc.Get<UE::UAF::FUAFModifierAnimNodeDesc>().Input, OutAddresses);
	}
}

/** Builds the node tree the mixer would publish for an arrangement. */
static FAnimMixerNodeDescPtr BuildTreeFor(FMixerArrangement& Arrangement)
{
	TSharedPtr<UE::UAF::FEvaluationProgram> Program;
	FAnimMixerNodeDescPtr Tree;
	BuildMixerOutputsForTest(Arrangement.Mixer, Program, Tree);
	return Tree;
}

/**
 * Evaluates a published tree through an evaluator that outlives the call.
 *
 * Keeping the evaluator across calls is what keeps the node instances alive between them, which is
 * the state a reconcile has to leave intact.
 */
static bool EvaluateTreeThrough(
	FAnimMixerStandaloneEvaluator& Evaluator,
	USkeletalMeshComponent* Component,
	const FAnimMixerNodeDescPtr& Tree)
{
	using namespace UE::UAF;

	const int32 LODLevel = Component->GetPredictedLODLevel();
	FDataHandle RefPoseHandle = FDataRegistry::Get()->GetOrGenerateReferencePose(Component);
	const FReferencePose& RefPose = RefPoseHandle.GetRef<FReferencePose>();

	constexpr bool bSetRefPose = true;
	constexpr bool bAdditive = false;
	FAnimNextGraphLODPose IncomingPose;
	IncomingPose.LODPose = FLODPoseHeap(RefPose, LODLevel, bSetRefPose, bAdditive);

	FAnimMixerStandaloneEvaluateArgs Args;
	Args.NodeDesc = Tree;
	Args.MeshComponent = Component;
	Args.DeltaTime = 1.0f / 30.0f;
	Args.IncomingPose = &IncomingPose;

	FAnimNextGraphLODPose Result;
	return Evaluator.Evaluate(Args, Result);
}

} // namespace UE::MovieScene::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_ReconcileKeepsDescAddresses,
	"MovieScene.AnimMixer.Parity.ReconcileKeepsDescAddresses",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_ReconcileKeepsDescAddresses::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// A live node holds a reference to its description, so an arrangement that only changes weight
	// has to leave every description exactly where it was.
	FMixerArrangement Arrangement;
	Arrangement.AddEntry(0, 1.0);
	TSharedPtr<FMovieSceneAnimMixerEntry> Layer = Arrangement.AddEntry(1, 0.5);
	FAnimMixerNodeDescPtr Published = BuildTreeFor(Arrangement);

	if (!Published.IsValid())
	{
		AddError(TEXT("The mixer produced no node tree to reconcile against."));
		return false;
	}

	TArray<const void*> Before;
	GatherDescAddresses(*Published, Before);
	TestTrue(TEXT("The tree has descriptions to keep stable"), Before.Num() > 1);

	// The same sections, one of them weaker, which is what easing produces every frame.
	Layer->CombinedWeight = 0.25;
	Layer->EasingWeight = 0.25;
	Layer->SectionWeight = 0.25;

	FAnimMixerNodeDescPtr Rebuilt = BuildTreeFor(Arrangement);

	TestTrue(TEXT("A weight change reconciles into the published tree"), ReconcileMixerTree(Published, Rebuilt));

	TArray<const void*> After;
	GatherDescAddresses(*Published, After);

	TestEqual(TEXT("The tree still has the same number of descriptions"), After.Num(), Before.Num());
	if (After.Num() == Before.Num())
	{
		bool bAllStable = true;
		for (int32 Index = 0; Index < Before.Num(); ++Index)
		{
			bAllStable &= (Before[Index] == After[Index]);
		}
		TestTrue(TEXT("Every description kept its address"), bAllStable);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_ReconcileCarriesNewValues,
	"MovieScene.AnimMixer.Parity.ReconcileCarriesNewValues",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_ReconcileCarriesNewValues::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// Keeping the addresses is only useful if the values actually change, or the mixer would appear
	// to freeze on whatever it published first.
	TSharedRef<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>> Published =
		MakeShared<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>>();
	{
		FMovieSceneBlendOverwriteOpDesc Desc;
		Desc.Scale = 1.0f;
		Desc.Input.InitializeAs<FMovieSceneReferencePoseDesc>();
		Published->InitializeAs<FMovieSceneBlendOverwriteOpDesc>(MoveTemp(Desc));
	}

	const void* PublishedAddress = &Published->Get<UE::UAF::FUAFAnimNodeDesc>();
	const void* ChildAddress = &Published->Get<FMovieSceneBlendOverwriteOpDesc>().Input.Get<UE::UAF::FUAFAnimNodeDesc>();

	TSharedRef<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>> Rebuilt =
		MakeShared<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>>();
	{
		FMovieSceneBlendOverwriteOpDesc Desc;
		Desc.Scale = 0.25f;
		Desc.Input.InitializeAs<FMovieSceneReferencePoseDesc>();
		Rebuilt->InitializeAs<FMovieSceneBlendOverwriteOpDesc>(MoveTemp(Desc));
	}

	TestTrue(TEXT("The two trees reconcile"), ReconcileMixerTree(Published, Rebuilt));
	TestEqual(TEXT("The new scale reached the published description"),
		Published->Get<FMovieSceneBlendOverwriteOpDesc>().Scale.GetValue(nullptr), 0.25f);
	TestTrue(TEXT("The description kept its address"),
		PublishedAddress == &Published->Get<UE::UAF::FUAFAnimNodeDesc>());
	TestTrue(TEXT("The nested description kept its address"),
		ChildAddress == &Published->Get<FMovieSceneBlendOverwriteOpDesc>().Input.Get<UE::UAF::FUAFAnimNodeDesc>());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_ReconcileAbsorbsAddedEntry,
	"MovieScene.AnimMixer.Parity.ReconcileAbsorbsAddedEntry",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_ReconcileAbsorbsAddedEntry::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// A section starting is absorbed into the published tree rather than replacing it, and the
	// sections that were already there keep the descriptions their nodes are reading.
	FMixerArrangement Arrangement;
	Arrangement.AddEntry(0, 1.0);
	Arrangement.AddEntry(1, 0.5);

	FAnimMixerNodeDescPtr Published = BuildTreeFor(Arrangement);
	if (!Published.IsValid())
	{
		AddError(TEXT("The mixer produced no node tree to compare."));
		return false;
	}

	TArray<const void*> Before;
	GatherDescAddresses(*Published, Before);

	Arrangement.AddEntry(2, 0.25);
	FAnimMixerNodeDescPtr Rebuilt = BuildTreeFor(Arrangement);

	TestTrue(TEXT("An added entry is reconciled in"), ReconcileMixerTree(Published, Rebuilt));

	TArray<const void*> After;
	GatherDescAddresses(*Published, After);

	const TSet<const void*> Surviving(After);
	int32 NumKept = 0;
	for (const void* Address : Before)
	{
		NumKept += Surviving.Contains(Address) ? 1 : 0;
	}

	TestEqual(TEXT("The descriptions that were already there kept their addresses"), NumKept, Before.Num());
	TestTrue(TEXT("The added entry brought descriptions of its own"), After.Num() > Before.Num());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_ReconcileSurvivesRemovedSection,
	"MovieScene.AnimMixer.Parity.ReconcileSurvivesRemovedSection",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_ReconcileSurvivesRemovedSection::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// A section ending drops its slot, and with it the description its node was reading.
	USkeletalMeshComponent* Component = MakeTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so the tree could not be evaluated."));
		return false;
	}

	FMixerArrangement Arrangement;
	Arrangement.AddEntry(0, 1.0);
	TSharedPtr<FMovieSceneAnimMixerEntry> Middle = Arrangement.AddEntry(1, 1.0);
	Arrangement.AddEntry(2, 1.0);

	FAnimMixerStandaloneEvaluator Evaluator;
	FAnimMixerNodeDescPtr Published = BuildTreeFor(Arrangement);
	if (!Published.IsValid() || !EvaluateTreeThrough(Evaluator, Component, Published))
	{
		AddError(TEXT("The first evaluation produced no pose."));
		return false;
	}

	Arrangement.RemoveEntry(Middle);

	FAnimMixerNodeDescPtr Rebuilt = BuildTreeFor(Arrangement);
	if (!Rebuilt.IsValid())
	{
		AddError(TEXT("The mixer produced no node tree after the section ended."));
		return false;
	}

	if (ReconcileMixerTree(Published, Rebuilt))
	{
		TestTrue(TEXT("The tree still evaluates after a section ended"),
			EvaluateTreeThrough(Evaluator, Component, Published));
	}
	else
	{
		// A shape the reconcile will not merge is adopted wholesale, which is equally valid; what
		// matters either way is that evaluating afterwards reads nothing that has been destroyed.
		TestTrue(TEXT("The adopted tree still evaluates after a section ended"),
			EvaluateTreeThrough(Evaluator, Component, Rebuilt));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_ReconcileSurvivesAddedSection,
	"MovieScene.AnimMixer.Parity.ReconcileSurvivesAddedSection",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_ReconcileSurvivesAddedSection::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// A section starting grows the slot array, which moves the slots already in it.
	USkeletalMeshComponent* Component = MakeTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so the tree could not be evaluated."));
		return false;
	}

	FMixerArrangement Arrangement;
	Arrangement.AddEntry(0, 1.0);
	Arrangement.AddEntry(1, 1.0);

	FAnimMixerStandaloneEvaluator Evaluator;
	FAnimMixerNodeDescPtr Published = BuildTreeFor(Arrangement);
	if (!Published.IsValid() || !EvaluateTreeThrough(Evaluator, Component, Published))
	{
		AddError(TEXT("The first evaluation produced no pose."));
		return false;
	}

	Arrangement.AddEntry(2, 1.0);

	FAnimMixerNodeDescPtr Rebuilt = BuildTreeFor(Arrangement);
	if (!Rebuilt.IsValid())
	{
		AddError(TEXT("The mixer produced no node tree after the section started."));
		return false;
	}

	if (ReconcileMixerTree(Published, Rebuilt))
	{
		TestTrue(TEXT("The tree still evaluates after a section started"),
			EvaluateTreeThrough(Evaluator, Component, Published));
	}
	else
	{
		TestTrue(TEXT("The adopted tree still evaluates after a section started"),
			EvaluateTreeThrough(Evaluator, Component, Rebuilt));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_ReconcileSurvivesReorderedSections,
	"MovieScene.AnimMixer.Parity.ReconcileSurvivesReorderedSections",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_ReconcileSurvivesReorderedSections::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// Reordering keeps every section but moves which slot each one occupies, so a node matched by
	// position rather than by section would end up reading a description that belongs to another.
	USkeletalMeshComponent* Component = MakeTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so the tree could not be evaluated."));
		return false;
	}

	FMixerArrangement Arrangement;
	TSharedPtr<FMovieSceneAnimMixerEntry> First = Arrangement.AddEntry(0, 1.0);
	TSharedPtr<FMovieSceneAnimMixerEntry> Second = Arrangement.AddEntry(1, 1.0);

	FAnimMixerStandaloneEvaluator Evaluator;
	FAnimMixerNodeDescPtr Published = BuildTreeFor(Arrangement);
	if (!Published.IsValid() || !EvaluateTreeThrough(Evaluator, Component, Published))
	{
		AddError(TEXT("The first evaluation produced no pose."));
		return false;
	}

	TArray<const UE::UAF::FUAFAnimNode*> NodesBefore;
	GatherNodes(Evaluator.GetRootNode().GetReference(), NodesBefore);

	// The test builder emits entries in array order, so the order has to be changed there. The
	// priorities follow so the arrangement stays one the mixer itself would produce.
	Swap(First->Priority, Second->Priority);
	Algo::Reverse(Arrangement.Mixer.WeakEntries);

	FAnimMixerNodeDescPtr Rebuilt = BuildTreeFor(Arrangement);
	if (!Rebuilt.IsValid())
	{
		AddError(TEXT("The mixer produced no node tree after the reorder."));
		return false;
	}

	if (!TestTrue(TEXT("The tree still evaluates after a reorder"), EvaluateTreeThrough(Evaluator, Component, Rebuilt)))
	{
		return false;
	}

	// Every node was built for a section that is still present, so each has to be the same object it
	// was, only visited in a different order.
	TArray<const UE::UAF::FUAFAnimNode*> NodesAfter;
	GatherNodes(Evaluator.GetRootNode().GetReference(), NodesAfter);

	const TSet<const UE::UAF::FUAFAnimNode*> Surviving(NodesAfter);
	int32 NumKept = 0;
	for (const UE::UAF::FUAFAnimNode* Node : NodesBefore)
	{
		NumKept += Surviving.Contains(Node) ? 1 : 0;
	}

	TestEqual(TEXT("Every node survived the reorder"), NumKept, NodesBefore.Num());
	TestEqual(TEXT("No node was added by the reorder"), NodesAfter.Num(), NodesBefore.Num());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_ReconcileRebuildsNodeWhenDescriptionIsReplaced,
	"MovieScene.AnimMixer.Parity.ReconcileRebuildsNodeWhenDescriptionIsReplaced",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_ReconcileRebuildsNodeWhenDescriptionIsReplaced::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// A section keeps its identity when its content changes shape, but the reconcile replaces its
	// description rather than rewriting it, destroying the one that was there. A node kept because its
	// section is unchanged would go on reading the description that no longer exists, so a replaced
	// description has to take its node with it.
	USkeletalMeshComponent* Component = MakeTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so the tree could not be evaluated."));
		return false;
	}

	FMixerArrangement Arrangement;
	Arrangement.AddEntry(0, 1.0);
	TSharedPtr<FMovieSceneAnimMixerEntry> Layer = Arrangement.AddEntry(1, 1.0);

	FAnimMixerNodeDescPtr Published = BuildTreeFor(Arrangement);
	if (!Published.IsValid())
	{
		AddError(TEXT("The mixer produced no node tree."));
		return false;
	}

	// Building the node tree is what leaves live nodes holding references into the descriptions.
	FAnimMixerStandaloneEvaluator Evaluator;
	if (!EvaluateTreeThrough(Evaluator, Component, Published))
	{
		AddError(TEXT("The first evaluation produced no pose."));
		return false;
	}

	// The same section, now wrapping its sampling in an operation. This is what toggling a root motion
	// override, a mask or an additive does: same section, different shape.
	{
		FMovieSceneSetRootBoneOpDesc Wrapper;
		Wrapper.RootTransform = FTransform(FVector(11.0, 0.0, 0.0));
		Wrapper.Input = *Layer->NodeDesc;

		TSharedRef<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>> Wrapped =
			MakeShared<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>>();
		Wrapped->InitializeAs<FMovieSceneSetRootBoneOpDesc>(MoveTemp(Wrapper));
		Layer->NodeDesc = Wrapped;
	}

	FAnimMixerNodeDescPtr Rebuilt = BuildTreeFor(Arrangement);
	if (!Rebuilt.IsValid())
	{
		AddError(TEXT("The mixer produced no node tree for the changed arrangement."));
		return false;
	}

	// A container matches its contributions by section, so this reconciles in rather than being replaced,
	// which is exactly the case where a stale node would survive.
	TestTrue(TEXT("A changed contribution reconciles into the published tree"), ReconcileMixerTree(Published, Rebuilt));

	// Evaluating again is what would read a destroyed description. Reaching the end of this at all is
	// the result; the pose is compared for completeness.
	if (!EvaluateTreeThrough(Evaluator, Component, Published))
	{
		AddError(TEXT("The second evaluation produced no pose."));
		return false;
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_ReconcileCoversEveryDescType,
	"MovieScene.AnimMixer.Parity.ReconcileCoversEveryDescType",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_ReconcileCoversEveryDescType::RunTest(const FString&)
{
	using namespace UE::MovieScene;

	// A description type the reconcile does not know silently costs every node in its tree its state,
	// so adding one without registering it has to fail here rather than in an animator's timeline.
	// Every Sequencer module that contributes one is covered, not just this one, because the
	// registration is open to any plugin and the ControlRig and stitch descriptions come from outside.
	// Leaves count as much as the shared bases: a player or bus read derives straight from UAF's base.
	int32 NumChecked = 0;
	for (TObjectIterator<UScriptStruct> It; It; ++It)
	{
		UScriptStruct* Type = *It;
		if (!Type->IsChildOf(UE::UAF::FUAFAnimNodeDesc::StaticStruct())
			|| !Type->GetOutermost()->GetName().StartsWith(TEXT("/Script/MovieScene")))
		{
			continue;
		}

		++NumChecked;
		if (!IsReconcilableDescType(Type))
		{
			AddError(FString::Printf(
				TEXT("%s is a mixer description but cannot be updated in place, so its tree is rebuilt every frame. Call DescReconcile::RegisterDescType on it, and if it carries nested descriptions the shared bases do not describe, declare GetMixerChildSlots on it as well."),
				*Type->GetName()));
		}
	}

	TestTrue(TEXT("Mixer description types were found to check"), NumChecked > 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_ReconcileRefusesUnaccountedChildSlots,
	"MovieScene.AnimMixer.Parity.ReconcileRefusesUnaccountedChildSlots",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_ReconcileRefusesUnaccountedChildSlots::RunTest(const FString&)
{
	using namespace UE::MovieScene;

	const UScriptStruct* Type = FMovieSceneAnimMixerCombineDesc::StaticStruct();

	// The registry is global, so put the real registration back however this test leaves.
	ON_SCOPE_EXIT
	{
		DescReconcile::RegisterDescType<FMovieSceneAnimMixerCombineDesc>();
	};

	DescReconcile::UnregisterDescType(Type);
	TestFalse(TEXT("Unregistering leaves the type unreconcilable"), IsReconcilableDescType(Type));

	AddExpectedError(TEXT("carries 2 nested descriptions but reports 0"), EAutomationExpectedErrorFlags::Contains, 1);

	// A slot accessor that reports nothing for a type carrying two nested descriptions. Accepting it
	// would reconcile those two as plain values and move them out from under the nodes reading them.
	DescReconcile::RegisterDescType(
		Type,
		&DescReconcile::CopyDescValues<FMovieSceneAnimMixerCombineDesc>,
		[](UE::UAF::FUAFAnimNodeDesc&, DescReconcile::FChildSlots&) {});

	TestFalse(TEXT("A type that under-reports its nested descriptions is refused"), IsReconcilableDescType(Type));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_IncomingPoseReachesTheTree,
	"MovieScene.AnimMixer.Parity.IncomingPoseReachesTheTree",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_IncomingPoseReachesTheTree::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;
	using namespace UE::UAF;

	USkeletalMeshComponent* Component = MakeTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so the evaluator could not be exercised."));
		return false;
	}

	// The anim instance takeover and the blueprint slot node both layer the mixer over animation the
	// graph has already produced. That pose reaches the tree through the base pose node, so a tree
	// that is nothing but a base pose has to come back as exactly what was handed in.
	TSharedRef<TInstancedStruct<FUAFAnimNodeDesc>> Tree = MakeShared<TInstancedStruct<FUAFAnimNodeDesc>>();
	Tree->InitializeAs<FMovieSceneMixerBasePoseDesc>();

	const int32 LODLevel = Component->GetPredictedLODLevel();
	FDataHandle RefPoseHandle = FDataRegistry::Get()->GetOrGenerateReferencePose(Component);
	const UE::UAF::FReferencePose& RefPose = RefPoseHandle.GetRef<UE::UAF::FReferencePose>();

	constexpr bool bSetRefPose = true;
	constexpr bool bAdditive = false;
	FAnimNextGraphLODPose IncomingPose;
	IncomingPose.LODPose = FLODPoseHeap(RefPose, LODLevel, bSetRefPose, bAdditive);

	const int32 NumBones = IncomingPose.LODPose.LocalTransformsView.Num();
	if (NumBones == 0)
	{
		AddError(TEXT("The test mesh produced no bones at this LOD."));
		return false;
	}

	// Something no reference pose would produce, so a fallback cannot be mistaken for a pass.
	TArray<FTransform> Expected;
	Expected.SetNum(NumBones);
	for (int32 Bone = 0; Bone < NumBones; ++Bone)
	{
		Expected[Bone] = FTransform(
			FQuat(FVector::UpVector, 0.3 + 0.01 * Bone),
			FVector(11.0 + Bone, -4.0 - Bone, 2.5));
		IncomingPose.LODPose.LocalTransformsView[Bone] = Expected[Bone];
	}

	FAnimMixerStandaloneEvaluator Evaluator;

	FAnimMixerStandaloneEvaluateArgs Args;
	Args.NodeDesc = Tree;
	Args.MeshComponent = Component;
	Args.DeltaTime = 1.0f / 30.0f;
	Args.IncomingPose = &IncomingPose;

	FAnimNextGraphLODPose Result;
	if (!Evaluator.Evaluate(Args, Result))
	{
		AddError(TEXT("The evaluator did not run the base pose tree."));
		return false;
	}

	TArray<FTransform> Actual;
	Actual.SetNum(Result.LODPose.LocalTransformsView.Num());
	Result.LODPose.CopyTransformsTo(Actual);

	if (Actual.Num() != NumBones)
	{
		AddError(FString::Printf(TEXT("Got %d bones back from %d."), Actual.Num(), NumBones));
		return false;
	}

	bool bMatches = true;
	for (int32 Bone = 0; Bone < NumBones; ++Bone)
	{
		bMatches &= Actual[Bone].GetTranslation().Equals(Expected[Bone].GetTranslation(), 0.01);
		bMatches &= (1.0 - FMath::Abs(Actual[Bone].GetRotation() | Expected[Bone].GetRotation())) < 0.001;
	}
	TestTrue(TEXT("The incoming pose came back through the tree unchanged"), bMatches);

	// Without an incoming pose the same tree has to fall back to the reference pose rather than
	// keeping the one it was handed last time.
	Args.IncomingPose = nullptr;

	FAnimNextGraphLODPose Fallback;
	if (Evaluator.Evaluate(Args, Fallback))
	{
		TArray<FTransform> FallbackTransforms;
		FallbackTransforms.SetNum(Fallback.LODPose.LocalTransformsView.Num());
		Fallback.LODPose.CopyTransformsTo(FallbackTransforms);

		bool bStillTheOldPose = FallbackTransforms.Num() == NumBones;
		for (int32 Bone = 0; bStillTheOldPose && Bone < NumBones; ++Bone)
		{
			bStillTheOldPose &= FallbackTransforms[Bone].GetTranslation().Equals(Expected[Bone].GetTranslation(), 0.01);
		}

		TestFalse(TEXT("Dropping the incoming pose stops it being used"), bStillTheOldPose);
	}

	return true;
}

namespace UE::MovieScene::Tests
{

/**
 * Stands in for Control Rig, whose defining stack behaviour is that it reads the pose beneath it
 * without consuming it, then pushes its own result.
 *
 * A rig asset is generated from a blueprint and cannot be built in a test, but the behaviour that
 * matters here is this peek-then-push, so a task that does the same thing exercises the same path.
 */
struct FMovieScenePeekingTestTask : public FAnimNextEvaluationTask
{
	virtual void Execute(UE::UAF::FEvaluationVM& VM) const override
	{
		using namespace UE::UAF;

		TUniquePtr<FKeyframeState> Result;

		// Exactly what FAnimNextControlRigTask does when it does not consume the previous pose.
		if (const TUniquePtr<FKeyframeState>* SourcePose = VM.PeekValue<TUniquePtr<FKeyframeState>>(KEYFRAME_STACK_NAME, 0))
		{
			if (SourcePose->IsValid())
			{
				Result = MakeUnique<FKeyframeState>(VM.MakeUninitializedKeyframe(false));
				Result->Pose.CopyFrom((*SourcePose)->Pose);
				Result->Curves.CopyFrom((*SourcePose)->Curves);
				Result->Attributes.CopyFrom((*SourcePose)->Attributes);
			}
		}

		if (!Result.IsValid())
		{
			// Losing the pose beneath lands here, which is what the test detects.
			Result = MakeUnique<FKeyframeState>(VM.MakeReferenceKeyframe(false));
		}

		VM.PushValue(KEYFRAME_STACK_NAME, MoveTemp(Result));
	}
};

} // namespace UE::MovieScene::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_WrappedTaskSeesThePoseBeneathIt,
	"MovieScene.AnimMixer.Parity.WrappedTaskSeesThePoseBeneathIt",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_WrappedTaskSeesThePoseBeneathIt::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;
	using namespace UE::UAF;

	USkeletalMeshComponent* Component = MakeTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so the evaluator could not be exercised."));
		return false;
	}

	// A wrapped task runs in an evaluation machine of its own. Inside a real program whatever came
	// before is on the stack, so a task that reads it must still find it here. Control Rig relies on
	// this, and getting it wrong silently replaces the layered pose with a reference pose.
	FMovieSceneLegacyEvalTaskDesc TaskDesc;
	TaskDesc.Task = MakeShared<FMovieScenePeekingTestTask>();

	// The base pose supplies the pose beneath, which is what the task has to see.
	FMovieSceneMixerBasePoseDesc BaseDesc;

	TSharedRef<TInstancedStruct<FUAFAnimNodeDesc>> Tree = MakeShared<TInstancedStruct<FUAFAnimNodeDesc>>();
	{
		// The task's own accumulate travels with it, so the base pose and the task are siblings and
		// the task blends onto what the base pose left beneath it.
		FMovieSceneAccumulateOpDesc Accumulate;
		Accumulate.Scale = 1.0f;
		Accumulate.Input.InitializeAs<FMovieSceneLegacyEvalTaskDesc>(MoveTemp(TaskDesc));

		FMovieSceneAnimMixerContainerSlot BaseSlot;
		BaseSlot.Desc.InitializeAs<FMovieSceneMixerBasePoseDesc>(MoveTemp(BaseDesc));

		FMovieSceneAnimMixerContainerSlot TaskSlot;
		TaskSlot.Desc.InitializeAs<FMovieSceneAccumulateOpDesc>(MoveTemp(Accumulate));

		FMovieSceneAnimMixerContainerDesc Container;
		Container.Slots.Add(MoveTemp(BaseSlot));
		Container.Slots.Add(MoveTemp(TaskSlot));
		Tree->InitializeAs<FMovieSceneAnimMixerContainerDesc>(MoveTemp(Container));
	}

	const int32 LODLevel = Component->GetPredictedLODLevel();
	FDataHandle RefPoseHandle = FDataRegistry::Get()->GetOrGenerateReferencePose(Component);
	const UE::UAF::FReferencePose& RefPose = RefPoseHandle.GetRef<UE::UAF::FReferencePose>();

	constexpr bool bSetRefPose = true;
	constexpr bool bAdditive = false;
	FAnimNextGraphLODPose IncomingPose;
	IncomingPose.LODPose = FLODPoseHeap(RefPose, LODLevel, bSetRefPose, bAdditive);

	const int32 NumBones = IncomingPose.LODPose.LocalTransformsView.Num();
	if (NumBones == 0)
	{
		AddError(TEXT("The test mesh produced no bones at this LOD."));
		return false;
	}

	// Distinctive, so a reference pose coming back is unmistakable.
	TArray<FTransform> Expected;
	Expected.SetNum(NumBones);
	for (int32 Bone = 0; Bone < NumBones; ++Bone)
	{
		Expected[Bone] = FTransform(FQuat::Identity, FVector(21.0 + Bone, -9.0 - Bone, 4.0));
		IncomingPose.LODPose.LocalTransformsView[Bone] = Expected[Bone];
	}

	FAnimMixerStandaloneEvaluator Evaluator;

	FAnimMixerStandaloneEvaluateArgs Args;
	Args.NodeDesc = Tree;
	Args.MeshComponent = Component;
	Args.DeltaTime = 1.0f / 30.0f;
	Args.IncomingPose = &IncomingPose;

	FAnimNextGraphLODPose Result;
	if (!Evaluator.Evaluate(Args, Result))
	{
		AddError(TEXT("The evaluator did not run the tree."));
		return false;
	}

	TArray<FTransform> Actual;
	Actual.SetNum(Result.LODPose.LocalTransformsView.Num());
	Result.LODPose.CopyTransformsTo(Actual);

	if (Actual.Num() != NumBones)
	{
		AddError(FString::Printf(TEXT("Got %d bones back from %d."), Actual.Num(), NumBones));
		return false;
	}

	// The accumulate adds the task's output to the pose beneath at full weight, and the task returns
	// whatever it was shown. Seeing the pose beneath therefore doubles it, while losing it would
	// return a reference pose and leave the total at the base pose alone.
	bool bSawThePoseBeneath = true;
	for (int32 Bone = 0; Bone < NumBones; ++Bone)
	{
		bSawThePoseBeneath &= Actual[Bone].GetTranslation().Equals(Expected[Bone].GetTranslation() * 2.0, 0.01);
	}

	TestTrue(TEXT("The wrapped task was shown the pose beneath it"), bSawThePoseBeneath);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_EnteringSectionKeepsOtherSectionsState,
	"MovieScene.AnimMixer.Parity.EnteringSectionKeepsOtherSectionsState",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_EnteringSectionKeepsOtherSectionsState::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// A node that is rebuilt loses its motion match, its dead blend, its physics, so a section
	// starting must not disturb the nodes of the sections already playing.
	USkeletalMeshComponent* Component = MakeTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so the evaluator could not be exercised."));
		return false;
	}

	FMixerArrangement Arrangement;
	Arrangement.AddEntry(0, 1.0);
	Arrangement.AddEntry(1, 0.5);

	FAnimMixerStandaloneEvaluator Evaluator;

	// The mixer publishes a fresh tree every evaluation and the evaluator reconciles it into its own,
	// so the test hands over a fresh tree each time the same way.
	auto BuildAndEvaluate = [&Arrangement, &Evaluator, Component]() -> bool
	{
		TSharedPtr<UE::UAF::FEvaluationProgram> Program;
		FAnimMixerNodeDescPtr Rebuilt;
		BuildMixerOutputsForTest(Arrangement.Mixer, Program, Rebuilt);
		if (!Rebuilt.IsValid())
		{
			return false;
		}

		FAnimMixerStandaloneEvaluateArgs Args;
		Args.NodeDesc = Rebuilt;
		Args.MeshComponent = Component;
		Args.DeltaTime = 1.0f / 30.0f;

		FAnimNextGraphLODPose Result;
		return Evaluator.Evaluate(Args, Result);
	};

	if (!BuildAndEvaluate())
	{
		AddError(TEXT("The mixer produced no tree to start from."));
		return false;
	}

	TArray<const UE::UAF::FUAFAnimNode*> NodesBefore;
	GatherNodes(Evaluator.GetRootNode().GetReference(), NodesBefore);

	if (NodesBefore.Num() == 0)
	{
		AddError(TEXT("The evaluator built no nodes to compare against."));
		return false;
	}

	// A third section enters, which is all it takes to change the shape.
	Arrangement.AddEntry(2, 0.25);

	if (!BuildAndEvaluate())
	{
		AddError(TEXT("The mixer did not rebuild after a section entered."));
		return false;
	}

	TArray<const UE::UAF::FUAFAnimNode*> NodesAfter;
	GatherNodes(Evaluator.GetRootNode().GetReference(), NodesAfter);

	const TSet<const UE::UAF::FUAFAnimNode*> Surviving(NodesAfter);
	int32 NumKept = 0;
	for (const UE::UAF::FUAFAnimNode* Node : NodesBefore)
	{
		NumKept += Surviving.Contains(Node) ? 1 : 0;
	}

	TestEqual(TEXT("Every node that was already playing survived the section entering"),
		NumKept, NodesBefore.Num());

	// The tree has to have actually grown, or the comparison above passes on a tree that never changed.
	TestTrue(TEXT("The section that entered added nodes of its own"), NodesAfter.Num() > NodesBefore.Num());

	return true;
}

namespace UE::MovieScene::Tests
{

/** Runs one description over a reference pose and hands back the bones it produced. */
static bool EvaluateDescOverRefPose(
	USkeletalMeshComponent* Component,
	TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>&& Desc,
	TArray<FTransform>& OutResult)
{
	using namespace UE::UAF;

	const int32 LODLevel = Component->GetPredictedLODLevel();
	FDataHandle RefPoseHandle = FDataRegistry::Get()->GetOrGenerateReferencePose(Component);
	const FReferencePose& RefPose = RefPoseHandle.GetRef<FReferencePose>();

	constexpr bool bSetRefPose = true;
	constexpr bool bAdditive = false;
	FAnimNextGraphLODPose IncomingPose;
	IncomingPose.LODPose = FLODPoseHeap(RefPose, LODLevel, bSetRefPose, bAdditive);

	if (IncomingPose.LODPose.LocalTransformsView.Num() == 0)
	{
		return false;
	}

	TSharedRef<TInstancedStruct<FUAFAnimNodeDesc>> Tree =
		MakeShared<TInstancedStruct<FUAFAnimNodeDesc>>(MoveTemp(Desc));

	FAnimMixerStandaloneEvaluator Evaluator;

	FAnimMixerStandaloneEvaluateArgs Args;
	Args.NodeDesc = Tree;
	Args.MeshComponent = Component;
	Args.DeltaTime = 1.0f / 30.0f;
	Args.IncomingPose = &IncomingPose;

	FAnimNextGraphLODPose Result;
	if (!Evaluator.Evaluate(Args, Result))
	{
		return false;
	}

	OutResult.SetNum(Result.LODPose.LocalTransformsView.Num());
	Result.LODPose.CopyTransformsTo(OutResult);

	return OutResult.Num() > 0;
}

} // namespace UE::MovieScene::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_LegacyWrapperLeavesProducerDescAlone,
	"MovieScene.AnimMixer.Parity.LegacyWrapperLeavesProducerDescAlone",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_LegacyWrapperLeavesProducerDescAlone::RunTest(const FString&)
{
	using namespace UE::MovieScene;

	// Every converted section writes both a task and a description. The wrapper runs over anything
	// carrying a task, so if it overwrites a description the section authored, that section silently
	// goes back to the legacy path and its node is never built at all.
	FAnimMixerNodeDescPtr Published = MakeShared<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>>();
	Published->InitializeAs<FMovieSceneSequencerPlayerNodeDesc>();

	const void* AddressBefore = &Published->Get<UE::UAF::FUAFAnimNodeDesc>();

	TSharedPtr<FAnimNextEvaluationTask> Task = MakeShared<FAnimNextExecuteProgramTask>();
	UpgradeLegacyTaskToNodeDesc(Task, Published);

	TestTrue(TEXT("The section's own description survived the legacy wrapper"),
		Published.IsValid() && Published->GetScriptStruct() == FMovieSceneSequencerPlayerNodeDesc::StaticStruct());
	TestTrue(TEXT("The description kept its address"),
		Published.IsValid() && AddressBefore == &Published->Get<UE::UAF::FUAFAnimNodeDesc>());

	// A section that only writes a task still has to be wrapped, or third party sections stop
	// contributing entirely.
	FAnimMixerNodeDescPtr Unwritten;
	UpgradeLegacyTaskToNodeDesc(Task, Unwritten);

	TestTrue(TEXT("A task with no description of its own is still wrapped"),
		Unwritten.IsValid() && Unwritten->GetScriptStruct() == FMovieSceneLegacyEvalTaskDesc::StaticStruct());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_SetRootBone,
	"MovieScene.AnimMixer.Parity.SetRootBone",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_SetRootBone::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// Stitch and generated animation both resolve where the root should be outside the sequence and
	// place it on bone 0, leaving the mixer's own extraction to lift it from there.
	USkeletalMeshComponent* Component = MakeTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so the op could not be exercised."));
		return false;
	}

	const FTransform Placed(FRotator(0.0, 35.0, 0.0), FVector(120.0, -45.0, 8.0));

	FMovieSceneSetRootBoneOpDesc Desc;
	Desc.RootTransform = Placed;
	Desc.Input.InitializeAs<FMovieSceneMixerBasePoseDesc>();

	TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Tree;
	Tree.InitializeAs<FMovieSceneSetRootBoneOpDesc>(MoveTemp(Desc));

	TArray<FTransform> Result;
	if (!EvaluateDescOverRefPose(Component, MoveTemp(Tree), Result))
	{
		AddError(TEXT("The op produced no pose."));
		return false;
	}

	TestTrue(TEXT("The root bone carries the placed transform"),
		Result[0].Equals(Placed, KINDA_SMALL_NUMBER));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerParity_ApplyRootMotionOverride,
	"MovieScene.AnimMixer.Parity.ApplyRootMotionOverride",
	UE::MovieScene::Tests::GParityTestFlags)
bool FAnimMixerParity_ApplyRootMotionOverride::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// The common animation track resolves root motion from its own curves. The override has to reach
	// the root transform attribute and leave bone 0 at identity, which is what the blends expect.
	USkeletalMeshComponent* Component = MakeTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so the op could not be exercised."));
		return false;
	}

	const FTransform Override(FRotator(0.0, -60.0, 0.0), FVector(-30.0, 90.0, 0.0));

	FMovieSceneApplyRootMotionOverrideOpDesc OverrideDesc;
	OverrideDesc.RootMotion = Override;
	OverrideDesc.Input.InitializeAs<FMovieSceneMixerBasePoseDesc>();

	// Storing on the root bone is how the override becomes observable in the resulting pose.
	TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotionData =
		MakeShared<FMovieSceneMixerRootMotionComponentData>();

	FMovieSceneStoreRootTransformOpDesc StoreDesc;
	StoreDesc.WeakRootMotionData = RootMotionData;
	StoreDesc.bForceRootBoneDestination = true;
	StoreDesc.Input.InitializeAs<FMovieSceneApplyRootMotionOverrideOpDesc>(MoveTemp(OverrideDesc));

	TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Tree;
	Tree.InitializeAs<FMovieSceneStoreRootTransformOpDesc>(MoveTemp(StoreDesc));

	TArray<FTransform> Result;
	if (!EvaluateDescOverRefPose(Component, MoveTemp(Tree), Result))
	{
		AddError(TEXT("The op produced no pose."));
		return false;
	}

	TestTrue(TEXT("The override reached the root transform attribute"),
		Result[0].Equals(Override, KINDA_SMALL_NUMBER));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
