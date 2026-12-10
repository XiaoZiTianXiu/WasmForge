// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Systems/MovieSceneAnimMixerSystem.h"

#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneRootMotionSection.h"
#include "MovieSceneRootMotionTargetDecoration.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Systems/ByteChannelEvaluatorSystem.h"
#include "Systems/MovieSceneMixerBakeTargetSystem.h"

#include "EntitySystem/BuiltInComponentTypes.h"
#include "AnimMixerComponentTypes.h"
#include "AnimMixerDescReconcile.h"
#include "AnimMixerNodes/MovieSceneAnimBusReadNode.h"
#include "MovieSceneAnimMixerModule.h"
#include "AnimMixerNodes/MovieSceneAnimMixerContainerNode.h"
#include "AnimMixerNodes/MovieSceneAnimMixerScopeNode.h"
#include "AnimMixerNodes/MovieSceneDeadBlendTransitionNode.h"
#include "AnimMixerNodes/MovieSceneLegacyEvalTaskNode.h"
#include "MovieSceneAnimInertialDeadBlendTransitionSection.h"
#include "Math/ScalarRegister.h"
#include "Misc/ScopeExit.h"
#include "Systems/MovieSceneAnimBusSystem.h"
#include "Systems/MovieSceneAnimMixerLegacyTaskSystem.h"
#include "AnimMixerOps/MovieSceneAnimMixerRootMotionOps.h"
#include "AnimMixerOps/MovieSceneAnimMixerBlendOps.h"
#include "EntitySystem/MovieSceneEntityIDs.h"
#include "EntitySystem/MovieSceneEntitySystemLinker.h"
#include "EntitySystem/MovieSceneEntitySystemRunner.h"
#include "EntitySystem/MovieSceneEntitySystemTask.h"
#include "EntitySystem/MovieSceneBoundObjectInstantiator.h"
#include "EntitySystem/MovieSceneBoundSceneComponentInstantiator.h"
#include "EntitySystem/Interrogation/MovieSceneInterrogationLinker.h"
#include "EntitySystem/MovieSceneEntityMutations.h"
#include "MovieSceneTracksComponentTypes.h"

#include "Systems/WeightAndEasingEvaluatorSystem.h"
#include "Systems/MovieScenePiecewiseDoubleBlenderSystem.h"
#include "Systems/MovieSceneTransformOriginSystem.h"
#include "EvaluationVM/Tasks/ExecuteProgram.h"
#include "EvaluationVM/Tasks/BlendKeyframes.h"
#include "EvaluationVM/Tasks/ApplyAdditiveKeyframe.h"
#include "EvaluationVM/Tasks/NormalizeRotations.h"
#include "EvaluationVM/Tasks/PushReferenceKeyframe.h"
#include "EvaluationVM/EvaluationVM.h"
#include "EvaluationVM/KeyframeState.h"
#include "EvaluationVM/EvaluationProgram.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "Animation/AnimRootMotionProvider.h"
#include "Algo/ForEach.h"
#include "Algo/MaxElement.h"
#include "Systems/MovieScenePropertyInstantiator.h"
#include "EntitySystem/Interrogation/MovieSceneInterrogatedPropertyInstantiator.h"
#include "EntitySystem/MovieScenePreAnimatedStateSystem.h"
#include "UObject/Object.h"
#include "EntitySystem/MovieSceneEntityGroupingSystem.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"
#include "Component/AnimNextComponent.h"
#include "Systems/MovieSceneAnimInstanceTargetSystem.h"
#include "Systems/MovieSceneAnimNextTargetSystem.h"
#include "Systems/MovieSceneAnimBlueprintTargetSystem.h"
#include "Systems/MovieSceneComponentTransformSystem.h"
#include "Systems/MovieSceneRootMotionSystem.h"
#include "AnimSubsystem_SequencerMixer.h"
#include "Sections/MovieSceneSkeletalAnimationSection.h"
#include "Systems/MovieSceneMixedSkeletalAnimationSystem.h"
#include "MirroringTask.h"
#include "MovieSceneAnimTransitionSectionBase.h"
#include "EvaluationVM/Tasks/TransitionEvaluationTask.h"
#include "EntitySystem/MovieSceneInstanceRegistry.h"
#include "MovieSceneAnimationMixerLayer.h"
#include "MovieSceneAnimBusSection.h"
#include "AnimMixerBusUtils.h"
#include "AnimMixerBakeEvaluation.h"
#include "EntitySystem/MovieSceneSequenceInstance.h"
#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneAnimMixerSystem)

FMovieSceneAnimBusTarget::FMovieSceneAnimBusTarget(FName InBusName)
	: BusName(InBusName)
{
}

namespace UE::MovieScene
{

// Filter for controlling which mixer entries are included in program building.
struct FProgramBuildFilter
{
	// Entries whose EntityOwner matches are skipped
	const TSet<FObjectKey>* ExcludeSections = nullptr;

	// If non-null, only entries whose EntityOwner matches are included
	const TSet<FObjectKey>* IncludeOnly = nullptr;

	// If >= 0, only entries with priority >= MinPriority are included
	int32 MinPriority = -1;

	// If >= 0, only entries with priority <= MaxPriority are included
	int32 MaxPriority = -1;

	// When true, skip ConvertRootMotionToWorldSpaceTask - result is in animation space
	bool bSkipRootMotionConversion = false;

	// When set, the conversion task writes the pre-conversion animation-space root here
	TSharedPtr<FTransform> CaptureAnimSpaceRoot;

	// When set, the conversion task writes the accumulated/initial-root transform here
	TSharedPtr<FTransform> CaptureAnimSpaceAccumulated;

	// When set, the conversion task writes how the anchored root reaches the rendered root, and where it renders, here
	TSharedPtr<FMovieSceneMixerRootMotionCapture> CaptureRootMotion;

	// When true, the program pushes its own reference (bind) base before the
	// first layer, so it resolves to a self-contained pose without consuming a
	// base from the stack. Used for bus-target mixers whose programs run inline
	// inside a consuming mixer's VM.
	bool bPushImplicitReferenceBase = false;
};

// Context needed for building evaluation programs.
struct FProgramBuildContext
{
	TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotion;
	const UMovieSceneRootMotionSystem* RootMotionSystem = nullptr;
	const UMovieSceneTransformOriginSystem* TransformOriginSystem = nullptr;
	UMovieSceneEntitySystemLinker* Linker = nullptr;
	USceneComponent* Component = nullptr;
	// Layer blend task builders, keyed by MixerLayer for this specific mixer.
	// Built from entities with {BoundObjectKey, MixerLayer, LayerBlendTask} matching this mixer's BoundObjectKey.
	const TMap<TWeakObjectPtr<UMovieSceneAnimationMixerLayer>, FLayerBlendTaskBuilder>* LayerBlendTaskMap = nullptr;
	// Decoration-provided layer weights. Multiplied into LayerWeight before inter-layer blending.
	const TMap<TWeakObjectPtr<UMovieSceneAnimationMixerLayer>, double>* DecorationLayerWeightMap = nullptr;
};

/**
 * Whether an entry is taking part in this evaluation at all.
 *
 * Both backends have to answer this the same way. Participation decides the accumulated weight the
 * intra-layer average is divided by, so an entry counted by one backend and not the other rescales
 * every other section in its priority group rather than only changing its own contribution.
 */
static bool EntryProducesOutput(const FMovieSceneAnimMixerEntry& Entry)
{
	return Entry.EvalTask.IsValid() || (Entry.NodeDesc.IsValid() && Entry.NodeDesc->IsValid());
}

// Returns true if the entry passes the filter (i.e. should be considered for inclusion)
static bool PassesFilter(const FMovieSceneAnimMixerEntry& Entry, const FProgramBuildFilter& Filter)
{
	if (Filter.ExcludeSections && Filter.ExcludeSections->Contains(Entry.EntityOwner))
	{
		return false;
	}
	if (Filter.IncludeOnly && !Filter.IncludeOnly->Contains(Entry.EntityOwner))
	{
		return false;
	}
	if (Filter.MinPriority >= 0 && Entry.Priority < Filter.MinPriority)
	{
		return false;
	}
	if (Filter.MaxPriority >= 0 && Entry.Priority > Filter.MaxPriority)
	{
		return false;
	}
	return true;
}

// Builds the ConvertRootMotionToWorldSpace task for a single mixer entry
// based on its root motion settings. Returns an empty optional if no
// conversion is needed.
static TOptional<FAnimNextConvertRootMotionToWorldSpaceTask> BuildSpaceConversionTask(
	const FMovieSceneAnimMixerEntry& MixerEntry,
	const FProgramBuildContext& Context,
	bool bRootComponentHasKeyedTransform)
{
	using ESpaceConversions = FAnimNextConvertRootMotionToWorldSpaceTask::ESpaceConversions;

	FTransform TransformOrigin  = FTransform::Identity;
	FTransform RootTransform    = FTransform::Identity;
	FVector    RootOffsetOrigin = FVector(ForceInitToZero);

	ESpaceConversions Conversion = ESpaceConversions::None;
	EMovieSceneRootMotionSpace ThisRootSpace = EMovieSceneRootMotionSpace::AnimationSpace;

	bool bUseAccumulatedOffset = false;
	FTransform ResolvedAnimSpaceAccumulatedTransform = FTransform::Identity;
	FTransform ResolvedInitialRootTransform = FTransform::Identity;

	if (MixerEntry.RootMotionSettings)
	{
		ThisRootSpace = MixerEntry.RootMotionSettings->RootMotionSpace;

		const bool bHasLocation = !MixerEntry.RootMotionSettings->RootLocation.IsZero();
		const bool bHasRotation = !MixerEntry.RootMotionSettings->RootRotation.IsIdentity();

		const EMovieSceneRootMotionTransformMode Mode = MixerEntry.RootMotionSettings->TransformMode;

		// Per-frame offsets driven by TransformMode.
		switch (Mode)
		{
			case EMovieSceneRootMotionTransformMode::Override:
				Conversion |= ESpaceConversions::RootTransformOverride;
				RootTransform = FTransform(
					MixerEntry.RootMotionSettings->RootRotation,
					MixerEntry.RootMotionSettings->RootLocation);
				break;

			case EMovieSceneRootMotionTransformMode::Offset:
			case EMovieSceneRootMotionTransformMode::AccumulatedOffset:
			case EMovieSceneRootMotionTransformMode::BoneMatch:
				if (bHasLocation || bHasRotation)
				{
					Conversion |= ESpaceConversions::RootTransformOffset;
					RootOffsetOrigin = MixerEntry.RootMotionSettings->RootOriginLocation;
					RootTransform = FTransform(
						MixerEntry.RootMotionSettings->RootRotation,
						MixerEntry.RootMotionSettings->RootLocation);
				}
				if (Mode == EMovieSceneRootMotionTransformMode::BoneMatch
					&& MixerEntry.BoneMatchTransform.IsSet())
				{
					Conversion |= ESpaceConversions::BoneMatchOffset;
				}
				break;

			case EMovieSceneRootMotionTransformMode::Asset:
			default:
				break;
		}

		// A section only uses the cache when it asked to. Otherwise a prior
		// section's entry would silently anchor this one.
		const bool bWantsCrossSectionAccumulation =
			Mode == EMovieSceneRootMotionTransformMode::AccumulatedOffset;
		const bool bWantsLoopAccumulation =
			MixerEntry.RootMotionSettings->LoopMode == EMovieSceneAnimLoopMode::Accumulated
			&& Mode != EMovieSceneRootMotionTransformMode::Override;

		UMovieSceneSection* OwnerSection = Cast<UMovieSceneSection>(MixerEntry.EntityOwner.ResolveObjectPtr());

		if (OwnerSection && Context.Linker && MixerEntry.InstanceHandle.IsValid())
		{
			if (auto* Settings = OwnerSection->FindDecoration<UMovieSceneRootMotionSettingsDecoration>())
			{
				if (Settings->bInitialRootTransformValid)
				{
					const FMovieSceneContext& MovieContext =
						Context.Linker->GetInstanceRegistry()->GetContext(MixerEntry.InstanceHandle);
					ResolvedInitialRootTransform = Settings->GetInitialRootTransformAtTime(
						MovieContext.GetTime(), MovieContext.GetFrameRate());
				}
			}
		}

		if (bWantsCrossSectionAccumulation || bWantsLoopAccumulation)
		{
			UMovieSceneAnimationMixerTrack* MixerTrack = OwnerSection
				? OwnerSection->GetTypedOuter<UMovieSceneAnimationMixerTrack>() : nullptr;
			UMovieSceneRootMotionSection* RootMotionSection = nullptr;
			if (MixerTrack)
			{
				if (auto* TargetDecoration = MixerTrack->FindDecoration<UMovieSceneRootMotionTargetDecoration>())
				{
					RootMotionSection = TargetDecoration->GetRootMotionSection();
				}
			}

			if (RootMotionSection && OwnerSection)
			{
				const FFrameTime SectionStart(OwnerSection->HasStartFrame()
					? OwnerSection->GetInclusiveStartFrame() : FFrameNumber(0));

				bUseAccumulatedOffset = RootMotionSection->HasApplicableAccumulatedEntry(
					SectionStart, OwnerSection, bWantsCrossSectionAccumulation);

				if (bUseAccumulatedOffset)
				{
					FFrameTime CurrentTime = SectionStart;
					if (Context.Linker && MixerEntry.InstanceHandle.IsValid())
					{
						CurrentTime = Context.Linker->GetInstanceRegistry()->GetContext(MixerEntry.InstanceHandle).GetTime();
					}

					ResolvedAnimSpaceAccumulatedTransform =
						RootMotionSection->GetAnimSpaceAccumulatedOffsetForSection(
							CurrentTime, OwnerSection, bWantsCrossSectionAccumulation);
				}
			}
		}
	}

	if (ThisRootSpace == EMovieSceneRootMotionSpace::AnimationSpace)
	{
		Conversion |= ESpaceConversions::ComponentToActorRotation;

		if (bRootComponentHasKeyedTransform)
		{
			Conversion |= ESpaceConversions::AnimationToWorld;
		}
		else if (Context.TransformOriginSystem && Context.TransformOriginSystem->GetTransformOrigin(MixerEntry.InstanceHandle, TransformOrigin))
		{
			Conversion |= ESpaceConversions::TransformOriginToWorld;
		}
	}
	else
	{
		Conversion |= ESpaceConversions::WorldSpaceComponentTransformCompensation;
	}

	if (Conversion != ESpaceConversions::None)
	{
		FAnimNextConvertRootMotionToWorldSpaceTask Task =
			FAnimNextConvertRootMotionToWorldSpaceTask::Make(
				Context.RootMotion, TransformOrigin, RootTransform, RootOffsetOrigin, Conversion);

		Task.InitialAnimRootTransform = ResolvedInitialRootTransform;
		Task.AnimSpaceAccumulatedTransform = bUseAccumulatedOffset
			? ResolvedAnimSpaceAccumulatedTransform
			: ResolvedInitialRootTransform;

		if (EnumHasAnyFlags(Conversion, ESpaceConversions::BoneMatchOffset) && MixerEntry.BoneMatchTransform.IsSet())
		{
			Task.BoneMatchTransform = MixerEntry.BoneMatchTransform.GetValue();
		}

		return Task;
	}

	return {};
}

// One section's contribution to a layer's notify dispatch. IntraLayerWeight is the
// section's normalized weight within its priority group, or for transitions the
// (1 - alpha) / alpha crossfade of from/to. Matches legacy MultiWayBlend semantics
// (non-additives normalize, additives don't).
struct FNotifyContribution
{
	TSharedPtr<FMovieSceneAnimMixerEntry> Entry;
	double IntraLayerWeight = 1.0;
};

// Per-layer notify dispatch info collected during program build, resolved into
// FSequencerMixerPendingNotifyBatch entries in a final reverse pass that walks layers
// top-to-bottom accumulating the exposure factor.
struct FNotifyLayerInfo
{
	double LayerWeight = 1.0;
	float MaskMaxBoneWeight = 1.0f;
	TArray<FNotifyContribution> Contributions;
};

// Build an evaluation program from a mixer's entries with optional filtering.
// Handles transition detection (transitions whose from/to sections are filtered out
// are ignored, and the surviving section is treated normally), priority grouping,
// blend stacks, root motion space conversion, and mirroring.
/**
 * Turns the mixer's resolved blend decisions into an evaluation program.
 *
 * The mixer's policy is expressed purely as calls on an emitter so a second backend can consume the
 * identical decisions. Emission order is program order: an operation consumes whatever the
 * operations before it contributed.
 */
struct FTaskProgramEmitter
{
	/** What one entry contributes, in the form the transition machinery expects for each of its sides. */
	using FOperandType = TSharedPtr<FAnimNextEvaluationTask>;

	TSharedPtr<UE::UAF::FEvaluationProgram> Program = MakeShared<UE::UAF::FEvaluationProgram>();

	/** A program carries no clock of its own; the systems driving it set one where it is needed. */
	void SetSequenceClock(float /*InSequenceDeltaTime*/)
	{
	}

	static bool CanEmit(const FMovieSceneAnimMixerEntry& Entry)
	{
		return EntryProducesOutput(Entry);
	}

	void EmitEntry(const TSharedPtr<FMovieSceneAnimMixerEntry>& Entry)
	{
		if (Entry->EvalTask.IsValid())
		{
			// A bus read carries what the bus holds this frame, looked up here where the writers have
			// already run, so the program never reaches back into the mixer system from a worker. The
			// task is copied because the entry's own task is shared with the program still executing
			// from the last frame.
			if (Entry->EvalTask->GetStruct() == FMovieSceneAnimBusReadTask::StaticStruct())
			{
				FMovieSceneAnimBusReadTask BusRead = static_cast<const FMovieSceneAnimBusReadTask&>(*Entry->EvalTask);
				if (const UMovieSceneAnimMixerSystem* MixerSystem = BusRead.MixerSystem.Get())
				{
					BusRead.BusData = MixerSystem->ReadBusData(BusRead.BoundObjectKey, BusRead.BusName);
				}
				Program->AppendTask(MoveTemp(BusRead));
				return;
			}

			Program->AppendTaskPtr(Entry->EvalTask);
			return;
		}

		// Push a reference pose to keep the stack at the depth the rest of the program expects. A
		// section that describes itself contributes no task here, but it was still counted, and the
		// accumulate that follows expects one pose per contributor.
		Program->AppendTask(FAnimNextPushReferenceKeyframeTask::MakeFromSkeleton());
	}

	void EmitMirror(UMirrorDataTable* MirrorTable)
	{
		TSharedPtr<FAnimNextEvaluationMirroringTask> MirrorTask = MakeShared<FAnimNextEvaluationMirroringTask>();
		MirrorTask->Setup.MirrorDataTable = MirrorTable;
		Program->AppendTaskPtr(MirrorTask);
	}

	void EmitExtractRootMotion(EMovieSceneRootMotionSource Source)
	{
		Program->AppendTask(FAnimNextExtractRootMotionTask::Make(Source));
	}

	void EmitResetRootBone()
	{
		Program->AppendTask(FAnimNextResetRootBoneTask::Make());
	}

	void EmitConvertRootMotionToWorldSpace(FAnimNextConvertRootMotionToWorldSpaceTask&& SpaceTask)
	{
		Program->AppendTask(MoveTemp(SpaceTask));
	}

	void EmitBakeRootAttributeToBone(const TSharedPtr<FMovieSceneMixerRootMotionComponentData>& RootMotion)
	{
		Program->AppendTask(FAnimNextBakeRootAttributeToBoneTask::Make(RootMotion));
	}

	void EmitPushReferencePose()
	{
		Program->AppendTask(FAnimNextPushReferenceKeyframeTask::MakeFromSkeleton());
	}

	void EmitApplyAdditive(float Weight)
	{
		Program->AppendTask(FAnimNextApplyAdditiveKeyframeTask::Make(Weight));
	}

	void EmitBlendOverwriteWithScale(float Scale)
	{
		Program->AppendTask(FMovieSceneBlendOverwriteAbsoluteTask::Make(Scale));
	}

	void EmitAccumulateAbsolute(float Scale)
	{
		Program->AppendTask(FMovieSceneAccumulateAbsoluteBlendTask::Make(Scale));
	}

	void EmitNormalizeRotations()
	{
		Program->AppendTask(FMovieSceneNormalizeRotationsWithRootMotionTask());
	}

	void EmitLayerBlend(const FLayerBlendTaskBuilder& Builder, double LayerWeight)
	{
		if (TSharedPtr<FAnimNextEvaluationTask> LayerBlendTask = Builder.Build(LayerWeight))
		{
			Program->AppendTaskPtr(MoveTemp(LayerBlendTask));
			return;
		}

		// A bound builder can still produce nothing this frame, and the layer is already on the stack.
		// Blend it plainly rather than appending nothing and leaving the run a pose deep.
		EmitBlendTwoPreserveRootMotion(static_cast<float>(LayerWeight));
	}

	void EmitBlendTwoPreserveRootMotion(float Weight)
	{
		Program->AppendTask(FAnimNextBlendTwoKeyframesPreserveRootMotionTask::Make(Weight));
	}

	/**
	 * Readies a transition to evaluate its two sides.
	 *
	 * The transition task has no update phase of its own, so the mixer drives it here, before the
	 * program that contains it runs.
	 */
	void PrepareTransition(
		const TSharedPtr<FMovieSceneAnimMixerEntry>& Entry,
		const FOperandType& From,
		const FOperandType& To,
		double BlendWeight,
		float DeltaTime)
	{
		if (FAnimNextTransitionEvaluationTask* TransitionTask =
			static_cast<FAnimNextTransitionEvaluationTask*>(Entry->EvalTask.Get()))
		{
			TransitionTask->Update(From, To, BlendWeight, DeltaTime);
		}
	}

	/** Collapses one side of a transition into a single operand that the transition can evaluate. */
	FOperandType MakeTransitionOperand(
		const TSharedPtr<FMovieSceneAnimMixerEntry>& WrapEntry,
		bool bNeedsMirror,
		bool bNeedsExtraction,
		TOptional<FAnimNextConvertRootMotionToWorldSpaceTask>& SpaceTask)
	{
		if (!bNeedsMirror && !bNeedsExtraction && !SpaceTask.IsSet())
		{
			return WrapEntry->EvalTask;
		}

		FTaskProgramEmitter SideEmitter;
		SideEmitter.EmitEntry(WrapEntry);

		if (bNeedsMirror)
		{
			SideEmitter.EmitMirror(WrapEntry->MirrorTable);
		}

		if (bNeedsExtraction)
		{
			SideEmitter.EmitExtractRootMotion(WrapEntry->RootMotionSettings->RootMotionSource);
		}

		if (SpaceTask.IsSet())
		{
			SideEmitter.EmitConvertRootMotionToWorldSpace(MoveTemp(SpaceTask.GetValue()));
		}

		TSharedPtr<FAnimNextExecuteProgramTask> WrappedTask = MakeShared<FAnimNextExecuteProgramTask>();
		WrappedTask->Program = SideEmitter.Program;
		return WrappedTask;
	}
};

/** Which section of which sequence instance a pose on the emitter's stack came from. */
struct FDescTreeContribution
{
	UE::MovieScene::FInstanceHandle Instance;
	FObjectKey Section;
};

/**
 * Turns the mixer's resolved blend decisions into a tree of anim node descriptions.
 *
 * Consumes exactly the same emission the task emitter does. Emission order is a postorder walk of
 * the tree it builds, so a producer pushes a description, a one-input operation wraps whatever is
 * on top, and a two-input operation combines the top two. A well-formed program therefore leaves
 * exactly one description behind, which is the root.
 */
struct FDescTreeEmitter
{
	using FOperandType = UE::MovieScene::FAnimMixerNodeDescPtr;

	TArray<UE::MovieScene::FAnimMixerNodeDescPtr> Stack;

	/**
	 * Which contribution each pose on the stack came from: the sequence instance plus its section, since
	 * the same section can be reached through different instances. Unset for anything that is not a
	 * contribution, such as the pose the mixer layers over.
	 */
	TArray<FDescTreeContribution> StackSections;

	/** The sequence's resolved delta, which the tree advances on in place of the graph's. */
	float SequenceDeltaTime = 0.0f;

	void SetSequenceClock(float InSequenceDeltaTime)
	{
		SequenceDeltaTime = InSequenceDeltaTime;
	}

	void Push(const UE::MovieScene::FAnimMixerNodeDescPtr& Desc, FDescTreeContribution Contribution = FDescTreeContribution())
	{
		Stack.Push(Desc);
		StackSections.Push(Contribution);
	}

	/** Seeds the pose the mixer layers on top of, as a node of its own at the bottom of the tree. */
	void SeedBasePose()
	{
		FMovieSceneMixerBasePoseDesc BasePose;

		// Seeded before anything else, so this is the tree's base pose. When the tree runs as a layer's
		// content, that pose is the animation the layer covers.
		BasePose.bAdoptsIncomingPose = true;

		Push(MakeDesc(MoveTemp(BasePose)));
	}

	/** The tree, once the policy has finished emitting. Null if emission was not well formed. */
	UE::MovieScene::FAnimMixerNodeDescPtr GetRoot() const
	{
		return Stack.Num() == 1 ? Stack.Last() : nullptr;
	}

	template<typename DescType>
	static UE::MovieScene::FAnimMixerNodeDescPtr MakeDesc(DescType&& InDesc)
	{
		// Initialize as the concrete type. Constructing from the base would slice the description
		// down to FUAFAnimNodeDesc.
		using FConcreteDescType = std::decay_t<DescType>;

		TSharedRef<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>> Result =
			MakeShared<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>>();
		Result->InitializeAs<FConcreteDescType>(Forward<DescType>(InDesc));
		return Result;
	}

	static TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> ToInstanced(const UE::MovieScene::FAnimMixerNodeDescPtr& Desc)
	{
		return Desc.IsValid() ? *Desc : TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>();
	}

	/** Applies a one-input operation to the pose being built, which keeps whose pose it is. */
	template<typename DescType>
	void ModifyCurrentPose(DescType&& InDesc)
	{
		if (Stack.Num() == 0)
		{
			return;
		}

		const FDescTreeContribution Contribution = StackSections.Pop();
		InDesc.Input = ToInstanced(Stack.Pop());
		Push(MakeDesc(Forward<DescType>(InDesc)), Contribution);
	}

	/**
	 * Blends the pose on top into what the run has accumulated beneath it.
	 *
	 * The operation travels with the contribution rather than sitting in a node above it, so a run is
	 * a flat list of children under one container and the container can match those children to
	 * sections. A postorder walk reaches them in emission order, so the operations still run in the
	 * sequence they were emitted.
	 */
	template<typename DescType>
	void BlendWithAccumulated(DescType&& InDesc)
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Instanced;
		Instanced.InitializeAs<std::decay_t<DescType>>(Forward<DescType>(InDesc));
		BlendWithAccumulated(MoveTemp(Instanced));
	}

	/**
	 * Blends using an operation a blend type described for itself.
	 *
	 * A blend type hands over a description already built rather than a type this emitter names, which
	 * is what lets a layer blend other than masking be added without this file knowing about it. The
	 * layer it consumes is attached here, because only the emitter knows what is on the stack.
	 */
	bool BlendWithAccumulated(TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>&& InDesc)
	{
		if (Stack.Num() < 2 || !InDesc.IsValid())
		{
			return false;
		}

		// Require an operation description. Everything blended into a run has to consume the pose
		// beneath it, and anything else would leave the layer unattached.
		FMovieSceneAnimMixerOpDesc* OpDesc = InDesc.GetMutablePtr<FMovieSceneAnimMixerOpDesc>();
		if (!OpDesc)
		{
			return false;
		}

		UE::MovieScene::FAnimMixerNodeDescPtr Layer = Stack.Pop();
		const FDescTreeContribution LayerContribution = StackSections.Pop();
		UE::MovieScene::FAnimMixerNodeDescPtr Base = Stack.Pop();
		const FDescTreeContribution BaseContribution = StackSections.Pop();

		OpDesc->Input = ToInstanced(Layer);

		TSharedRef<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>> BlendedDesc =
			MakeShared<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>>(MoveTemp(InDesc));

		FMovieSceneAnimMixerContainerSlot BlendedSlot;
		BlendedSlot.Desc = ToInstanced(BlendedDesc);
		BlendedSlot.Section = LayerContribution.Section;
		BlendedSlot.Instance = LayerContribution.Instance;

		// Add to the container beneath if the run is still open. Anything wrapping that container
		// closes the run, because the wrapper is then what sits on top.
		if (Base.IsValid() && Base->GetPtr<FMovieSceneAnimMixerContainerDesc>() != nullptr)
		{
			Base->GetMutable<FMovieSceneAnimMixerContainerDesc>().Slots.Add(MoveTemp(BlendedSlot));
			Push(Base, BaseContribution);
			return true;
		}

		FMovieSceneAnimMixerContainerSlot BaseSlot;
		BaseSlot.Desc = ToInstanced(Base);
		BaseSlot.Section = BaseContribution.Section;
		BaseSlot.Instance = BaseContribution.Instance;

		FMovieSceneAnimMixerContainerDesc Container;
		Container.SequenceDeltaTime.SetConstantValue(SequenceDeltaTime);
		Container.Slots.Add(MoveTemp(BaseSlot));
		Container.Slots.Add(MoveTemp(BlendedSlot));
		Push(MakeDesc(MoveTemp(Container)));
		return true;
	}

	/** Crossfades prepared by PrepareTransition, consumed when the policy emits that entry. */
	TMap<FMovieSceneAnimMixerEntry*, UE::MovieScene::FAnimMixerNodeDescPtr> PreparedTransitions;

	/**
	 * Builds the transition as a node over its two sides.
	 *
	 * A tree has an update phase of its own, so unlike the task form there is nothing to drive from
	 * out here; the resulting node advances itself when the graph updates.
	 */
	void PrepareTransition(
		const TSharedPtr<FMovieSceneAnimMixerEntry>& Entry,
		const FOperandType& From,
		const FOperandType& To,
		double BlendWeight,
		float DeltaTime)
	{
		// A dead blend does not take a weight from here: it drives its own blend from how long it has
		// been running, and extrapolates the outgoing side rather than continuing to evaluate it.
		if (const UMovieSceneAnimInertialDeadBlendTransitionSection* DeadBlendSection =
			Cast<UMovieSceneAnimInertialDeadBlendTransitionSection>(Entry->EntityOwner.ResolveObjectPtr()))
		{
			FMovieSceneDeadBlendTransitionDesc DeadBlendDesc =
				UE::MovieScene::MakeDeadBlendTransitionDesc(*DeadBlendSection);
			DeadBlendDesc.Base = ToInstanced(From);
			DeadBlendDesc.Layer = ToInstanced(To);

			PreparedTransitions.Add(Entry.Get(), MakeDesc(MoveTemp(DeadBlendDesc)));
			return;
		}

		FMovieSceneBlendTwoPreserveRootMotionCombineDesc CrossfadeDesc;
		CrossfadeDesc.Weight = static_cast<float>(BlendWeight);
		CrossfadeDesc.Base = ToInstanced(From);
		CrossfadeDesc.Layer = ToInstanced(To);

		PreparedTransitions.Add(Entry.Get(), MakeDesc(MoveTemp(CrossfadeDesc)));
	}

	static bool CanEmit(const FMovieSceneAnimMixerEntry& Entry)
	{
		return EntryProducesOutput(Entry);
	}

	void EmitEntry(const TSharedPtr<FMovieSceneAnimMixerEntry>& Entry)
	{
		if (const UE::MovieScene::FAnimMixerNodeDescPtr* Transition = PreparedTransitions.Find(Entry.Get()))
		{
			Push(*Transition, FDescTreeContribution{ Entry->InstanceHandle, Entry->EntityOwner });
			return;
		}

		// Copied rather than shared: the section keeps rewriting its own description from its system,
		// with no regard for the nodes reading the published tree, so the tree never aliases it. This
		// matters when a single contribution ends up as the root, where nothing else would copy it.
		UE::MovieScene::FAnimMixerNodeDescPtr Copy;
		if (Entry->NodeDesc.IsValid())
		{
			Copy = MakeShared<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>>(*Entry->NodeDesc);

			// A bus read carries what the bus holds this frame, looked up here where the writers have
			// already run, so the reading node never reaches back into the mixer system from its own
			// thread.
			if (FMovieSceneAnimBusReadDesc* BusRead = Copy->GetMutablePtr<FMovieSceneAnimBusReadDesc>())
			{
				if (const UMovieSceneAnimMixerSystem* MixerSystem = BusRead->MixerSystem.Get())
				{
					BusRead->BusData = MixerSystem->ReadBusData(BusRead->BoundObjectKey, BusRead->BusName);
				}
			}
		}
		Push(Copy, FDescTreeContribution{ Entry->InstanceHandle, Entry->EntityOwner });
	}

	void EmitMirror(UMirrorDataTable* MirrorTable)
	{
		FMovieSceneMirrorOpDesc MirrorDesc;
		MirrorDesc.MirrorDataTable = MirrorTable;
		ModifyCurrentPose(MoveTemp(MirrorDesc));
	}

	void EmitExtractRootMotion(EMovieSceneRootMotionSource Source)
	{
		FMovieSceneExtractRootMotionOpDesc ExtractDesc;
		ExtractDesc.Source = Source;
		ModifyCurrentPose(MoveTemp(ExtractDesc));
	}

	void EmitResetRootBone()
	{
		// The bake put the accumulated root onto bone 0 for a producer that reads it, and the pose it
		// wrote to goes on to be blended. Left there the motion is applied twice: once from the bone
		// and again when the attribute is stored.
		FMovieSceneSetRootBoneOpDesc ResetDesc;
		ResetDesc.RootTransform = FTransform::Identity;
		ModifyCurrentPose(MoveTemp(ResetDesc));
	}

	/** The tree's description of the same conversion a program runs as SpaceTask. */
	static FMovieSceneConvertRootMotionToWorldSpaceOpDesc MakeConvertRootMotionToWorldSpaceDesc(const FAnimNextConvertRootMotionToWorldSpaceTask& SpaceTask)
	{
		FMovieSceneConvertRootMotionToWorldSpaceOpDesc ConvertDesc;
		ConvertDesc.Settings.WeakRootMotionData = SpaceTask.WeakRootMotionData;
		ConvertDesc.Settings.RootTransform = SpaceTask.RootTransform;
		ConvertDesc.Settings.TransformOrigin = SpaceTask.TransformOrigin;
		ConvertDesc.Settings.RootOffsetOrigin = SpaceTask.RootOffsetOrigin;
		ConvertDesc.Settings.AnimSpaceAccumulatedTransform = SpaceTask.AnimSpaceAccumulatedTransform;
		ConvertDesc.Settings.InitialAnimRootTransform = SpaceTask.InitialAnimRootTransform;
		ConvertDesc.Settings.BoneMatchTransform = SpaceTask.BoneMatchTransform;
		ConvertDesc.Settings.Conversions = SpaceTask.Conversions;
		ConvertDesc.Settings.CaptureAnimSpaceRoot = SpaceTask.CaptureAnimSpaceRoot;
		ConvertDesc.Settings.CaptureAnimSpaceAccumulated = SpaceTask.CaptureAnimSpaceAccumulated;
		ConvertDesc.Settings.CaptureRootMotion = SpaceTask.CaptureRootMotion;
		return ConvertDesc;
	}

	void EmitConvertRootMotionToWorldSpace(FAnimNextConvertRootMotionToWorldSpaceTask&& SpaceTask)
	{
		ModifyCurrentPose(MakeConvertRootMotionToWorldSpaceDesc(SpaceTask));
	}

	void EmitBakeRootAttributeToBone(const TSharedPtr<FMovieSceneMixerRootMotionComponentData>& RootMotion)
	{
		FMovieSceneBakeRootAttributeToBoneOpDesc BakeDesc;
		BakeDesc.WeakRootMotionData = RootMotion;
		ModifyCurrentPose(MoveTemp(BakeDesc));
	}

	void EmitPushReferencePose()
	{
		Push(MakeDesc(FMovieSceneReferencePoseDesc()));
	}

	void EmitApplyAdditive(float Weight)
	{
		FMovieSceneApplyAdditiveOpDesc AdditiveDesc;
		AdditiveDesc.Weight = Weight;
		BlendWithAccumulated(MoveTemp(AdditiveDesc));
	}

	void EmitBlendOverwriteWithScale(float Scale)
	{
		FMovieSceneBlendOverwriteOpDesc OverwriteDesc;
		OverwriteDesc.Scale = Scale;
		ModifyCurrentPose(MoveTemp(OverwriteDesc));
	}

	void EmitAccumulateAbsolute(float Scale)
	{
		FMovieSceneAccumulateOpDesc AccumulateDesc;
		AccumulateDesc.Scale = Scale;
		BlendWithAccumulated(MoveTemp(AccumulateDesc));
	}

	void EmitNormalizeRotations()
	{
		ModifyCurrentPose(FMovieSceneSanitizeOpDesc());
	}

	void EmitLayerBlend(const FLayerBlendTaskBuilder& Builder, double LayerWeight)
	{
		// Whatever the layer's blend type describes for itself. A blend type that has no description
		// yet still blends, just without whatever it does per bone or per curve, rather than dropping
		// the layer entirely.
		if (Builder.BuildDesc)
		{
			TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Described = Builder.BuildDesc(LayerWeight);

			// A blend type that could not describe itself this frame, or described something that is
			// not an operation, still has a layer waiting on the stack. Leaving it there ends the run
			// holding two poses, and the whole tree is discarded for want of one, so blend the layer
			// plainly rather than not at all.
			if (Described.IsValid() && BlendWithAccumulated(MoveTemp(Described)))
			{
				return;
			}
		}

		FMovieSceneBlendTwoPreserveRootMotionOpDesc BlendDesc;
		BlendDesc.Weight = static_cast<float>(LayerWeight);
		BlendWithAccumulated(MoveTemp(BlendDesc));
	}

	void EmitBlendTwoPreserveRootMotion(float Weight)
	{
		FMovieSceneBlendTwoPreserveRootMotionOpDesc BlendDesc;
		BlendDesc.Weight = Weight;
		BlendWithAccumulated(MoveTemp(BlendDesc));
	}

	/** Collapses one side of a transition into a single description the transition can evaluate. */
	FOperandType MakeTransitionOperand(
		const TSharedPtr<FMovieSceneAnimMixerEntry>& WrapEntry,
		bool bNeedsMirror,
		bool bNeedsExtraction,
		TOptional<FAnimNextConvertRootMotionToWorldSpaceTask>& SpaceTask)
	{
		FDescTreeEmitter SideEmitter;

		// The operand is built by an emitter of its own, so it has to be told the same clock or
		// anything it builds that carries one would advance on real time instead of the sequence's.
		SideEmitter.SetSequenceClock(SequenceDeltaTime);
		SideEmitter.EmitEntry(WrapEntry);

		if (bNeedsMirror)
		{
			SideEmitter.EmitMirror(WrapEntry->MirrorTable);
		}

		if (bNeedsExtraction)
		{
			SideEmitter.EmitExtractRootMotion(WrapEntry->RootMotionSettings->RootMotionSource);
		}

		if (SpaceTask.IsSet())
		{
			SideEmitter.EmitConvertRootMotionToWorldSpace(MoveTemp(SpaceTask.GetValue()));
		}

		return SideEmitter.GetRoot();
	}
};

// Does NOT include FAnimNextStoreRootTransformTask - caller adds that if needed.
// If OutNotifyBatches is non-null, per-section anim-notify batches are appended with
// their effective final dispatch weight.
template<typename EmitterType>
static bool BuildProgramFromEntries(
	EmitterType& Emitter,
	const FMovieSceneAnimMixer& Mixer,
	const FProgramBuildContext& Context,
	const FProgramBuildFilter& Filter = {},
	TArray<FSequencerMixerPendingNotifyBatch>* OutNotifyBatches = nullptr)
{
	// Crossfade alpha of the transition entry, captured before the transition pass
	// overwrites CombinedWeight to 1.0 (see transition handling below).
	TMap<FMovieSceneAnimMixerEntry*, double> TransitionAlphaByEntry;

	// Populated as we walk each priority/layer group; resolved into OutNotifyBatches after the
	// main loop so we can compute each layer's exposure given the higher layers above it.
	TArray<FNotifyLayerInfo> NotifyLayers;
	// First pass: determine which non-transition entries pass the filter.
	// We need this to decide which transitions are valid.
	TSet<FObjectKey> IncludedSectionOwners;
	for (const TWeakPtr<FMovieSceneAnimMixerEntry>& WeakEntry : Mixer.WeakEntries)
	{
		TSharedPtr<FMovieSceneAnimMixerEntry> Entry = WeakEntry.Pin();
		if (!Entry || !EmitterType::CanEmit(*Entry) || Entry->bIsTransition)
		{
			continue;
		}
		if (PassesFilter(*Entry, Filter))
		{
			// Skip entries whose mixer layer row is muted/disabled on the mixer track.
			if (UMovieSceneAnimationMixerTrack* MixerTrack = Mixer.OwnerTrack.Get())
			{
				if (MixerTrack->IsRowEvalDisabled(Entry->Priority))
				{
					continue;
				}
			}
			IncludedSectionOwners.Add(Entry->EntityOwner);
		}
	}

	// The tree advances on the sequence's clock rather than the host graph's, so that anything timed
	// within it keeps step with the playhead and stands still when the playhead does. A node that has to
	// stay on real time reads the graph's clock back off the scoped FMovieSceneMixerGraphClock instead.
	{
		// A bake marks every sample as a jump so it triggers nothing, but its samples are a fixed
		// interval apart and stateful nodes have to advance across them. The bake's own interval
		// stands in for the sequence delta there.
		const UMovieSceneMixerBakeTargetSystem* BakeSystem =
			Context.Linker ? Context.Linker->FindSystem<UMovieSceneMixerBakeTargetSystem>() : nullptr;
		const bool bBaking = BakeSystem && BakeSystem->bBakeActive;

		float SequenceDeltaTime = bBaking ? BakeSystem->BakeDeltaTime : 0.0f;
		if (!bBaking)
		{
			for (const TWeakPtr<FMovieSceneAnimMixerEntry>& WeakEntry : Mixer.WeakEntries)
			{
				TSharedPtr<FMovieSceneAnimMixerEntry> Entry = WeakEntry.Pin();
				if (Context.Linker && Entry && Entry->InstanceHandle.IsValid())
				{
					const FMovieSceneContext& MovieContext =
						Context.Linker->GetInstanceRegistry()->GetContext(Entry->InstanceHandle);

					// A jump reports the whole distance travelled as the delta, which would run anything
					// timed straight through to its end in a single update.
					SequenceDeltaTime = MovieContext.HasJumped()
						? 0.0f
						: static_cast<float>(MovieContext.GetFrameRate().AsSeconds(MovieContext.GetDelta()));
					break;
				}
			}
		}

		Emitter.SetSequenceClock(SequenceDeltaTime);
	}

	USceneComponent* Component = Context.Component;
	AActor* Owner = Component ? Component->GetOwner() : nullptr;
	USceneComponent* Root = Owner ? Owner->GetRootComponent() : nullptr;
	const bool bRootComponentHasKeyedTransform = (Root && Context.RootMotionSystem && Context.RootMotionSystem->IsTransformKeyed(Root));

	// Second pass: handle transitions. A transition is only valid if BOTH its from and to
	// sections are in the included set. If a transition is invalid (one side is filtered out),
	// the surviving section is treated normally (not added to SectionsInTransition).
	TSet<FObjectKey> SectionsInTransition;

	// Emitting a transition rewrites its entry's weights, and both backends are emitted from the same
	// entries. The originals are put back afterwards so the second pass reads the crossfade alpha
	// rather than the value the first pass left behind.
	struct FRestoredTransitionWeights
	{
		TSharedPtr<FMovieSceneAnimMixerEntry> Entry;
		double CombinedWeight = 0.0;
		double SectionWeight = 0.0;
	};

	TArray<FRestoredTransitionWeights, TInlineAllocator<4>> TransitionWeightsToRestore;

	ON_SCOPE_EXIT
	{
		for (const FRestoredTransitionWeights& Restored : TransitionWeightsToRestore)
		{
			Restored.Entry->CombinedWeight = Restored.CombinedWeight;
			Restored.Entry->SectionWeight = Restored.SectionWeight;
		}
	};

	for (const TWeakPtr<FMovieSceneAnimMixerEntry>& WeakEntry : Mixer.WeakEntries)
	{
		TSharedPtr<FMovieSceneAnimMixerEntry> Entry = WeakEntry.Pin();
		if (!Entry || !Entry->bIsTransition || !EmitterType::CanEmit(*Entry))
		{
			continue;
		}
		if (!PassesFilter(*Entry, Filter))
		{
			continue;
		}

		UMovieSceneAnimTransitionSectionBase* TransitionSection = Cast<UMovieSceneAnimTransitionSectionBase>(Entry->EntityOwner.ResolveObjectPtr());
		if (!TransitionSection || !TransitionSection->IsValid())
		{
			continue;
		}

		FObjectKey FromKey(TransitionSection->FromSection);
		FObjectKey ToKey(TransitionSection->ToSection);

		// Only activate this transition if both from/to are included
		if (!IncludedSectionOwners.Contains(FromKey) || !IncludedSectionOwners.Contains(ToKey))
		{
			continue;
		}

		SectionsInTransition.Add(FromKey);
		SectionsInTransition.Add(ToKey);

		TSharedPtr<FMovieSceneAnimMixerEntry> FromEntry = Mixer.FindEntryByOwner(FromKey);
		TSharedPtr<FMovieSceneAnimMixerEntry> ToEntry = Mixer.FindEntryByOwner(ToKey);

		// Wrap from/to tasks in mini-programs that include mirroring and
		// space conversion so the transition blends in world space. This is
		// required for AccumulatedOffset (different starting positions) and
		// is more correct in general when sections have different settings.
		auto WrapEntryTask = [&](const TSharedPtr<FMovieSceneAnimMixerEntry>& WrapEntry)
			-> typename EmitterType::FOperandType
		{
			if (!WrapEntry || !EmitterType::CanEmit(*WrapEntry))
			{
				return nullptr;
			}

			bool bNeedsMirror = (WrapEntry->MirrorTable != nullptr);
			bool bNeedsExtraction = WrapEntry->RootMotionSettings.IsSet();
			TOptional<FAnimNextConvertRootMotionToWorldSpaceTask> SpaceTask;
			if (!Filter.bSkipRootMotionConversion)
			{
				SpaceTask = BuildSpaceConversionTask(*WrapEntry, Context, bRootComponentHasKeyedTransform);
			}

			if (Filter.CaptureAnimSpaceRoot && SpaceTask.IsSet())
			{
				SpaceTask->CaptureAnimSpaceRoot = Filter.CaptureAnimSpaceRoot;
			}
			if (Filter.CaptureAnimSpaceAccumulated && SpaceTask.IsSet())
			{
				SpaceTask->CaptureAnimSpaceAccumulated = Filter.CaptureAnimSpaceAccumulated;
			}
			if (Filter.CaptureRootMotion && SpaceTask.IsSet())
			{
				SpaceTask->CaptureRootMotion = Filter.CaptureRootMotion;
			}

			return Emitter.MakeTransitionOperand(WrapEntry, bNeedsMirror, bNeedsExtraction, SpaceTask);
		};

		typename EmitterType::FOperandType FromOperand = WrapEntryTask(FromEntry);
		typename EmitterType::FOperandType ToOperand = WrapEntryTask(ToEntry);

		float DeltaTime = 0.0f;
		if (Context.Linker && Entry->InstanceHandle.IsValid())
		{
			const FMovieSceneContext& MovieContext = Context.Linker->GetInstanceRegistry()->GetContext(Entry->InstanceHandle);
			const FFrameTime FrameDelta = MovieContext.GetDelta();
			const FFrameRate FrameRate = MovieContext.GetFrameRate();
			DeltaTime = static_cast<float>(FrameDelta.AsDecimal() / FrameRate.AsDecimal());
		}

		Emitter.PrepareTransition(Entry, FromOperand, ToOperand, Entry->CombinedWeight, DeltaTime);

		// Compute the interpolated section weight for the layer blend.
		// The transition's CombinedWeight is the crossfade alpha (0..1).
		double TransitionAlpha = Entry->CombinedWeight;
		double FromWeight = FromEntry ? FromEntry->SectionWeight : 1.0;
		double ToWeight = ToEntry ? ToEntry->SectionWeight : 1.0;

		FRestoredTransitionWeights& Restored = TransitionWeightsToRestore.AddDefaulted_GetRef();
		Restored.Entry = Entry;
		Restored.CombinedWeight = Entry->CombinedWeight;
		Restored.SectionWeight = Entry->SectionWeight;

		Entry->SectionWeight = FMath::Lerp(FromWeight, ToWeight, TransitionAlpha);
		Entry->CombinedWeight = 1.0;

		TransitionAlphaByEntry.Add(Entry.Get(), TransitionAlpha);
	}

	// Third pass: collect all entries that will actually be evaluated.
	// Non-transition entries that pass filter AND aren't handled by a transition,
	// plus transition entries whose from/to are both valid.
	TArray<TSharedPtr<FMovieSceneAnimMixerEntry>> FinalEntries;
	for (const TWeakPtr<FMovieSceneAnimMixerEntry>& WeakEntry : Mixer.WeakEntries)
	{
		TSharedPtr<FMovieSceneAnimMixerEntry> Entry = WeakEntry.Pin();
		if (!Entry || !EmitterType::CanEmit(*Entry))
		{
			continue;
		}
		if (!PassesFilter(*Entry, Filter))
		{
			continue;
		}
		if (UMovieSceneAnimationMixerTrack* MixerTrack = Mixer.OwnerTrack.Get())
		{
			if (MixerTrack->IsRowEvalDisabled(Entry->Priority))
			{
				continue;
			}
		}
		// Skip non-transition entries that are handled by a valid transition
		if (!Entry->bIsTransition && SectionsInTransition.Contains(Entry->EntityOwner))
		{
			continue;
		}
		// Skip transition entries whose from/to aren't both included
		if (Entry->bIsTransition)
		{
			UMovieSceneAnimTransitionSectionBase* TransitionSection = Cast<UMovieSceneAnimTransitionSectionBase>(Entry->EntityOwner.ResolveObjectPtr());
			if (!TransitionSection || !TransitionSection->IsValid())
			{
				continue;
			}
			if (!IncludedSectionOwners.Contains(FObjectKey(TransitionSection->FromSection)) ||
				!IncludedSectionOwners.Contains(FObjectKey(TransitionSection->ToSection)))
			{
				continue;
			}
		}
		FinalEntries.Add(Entry);
	}

	if (FinalEntries.Num() == 0)
	{
		return false;
	}


	// Self-contained programs (bus targets) run with no base on the stack, so push
	// a reference pose for the first layer to blend against.
	if (Filter.bPushImplicitReferenceBase)
	{
		Emitter.EmitPushReferencePose();
	}

	const int32 NumEntries = FinalEntries.Num();

	// Helper: determine if a priority group needs a weighted average (multiple non-additive entries).
	auto LookaheadComputeAccumulatedWeight = [&FinalEntries, NumEntries](int32 StartAtIndex, int32 Priority, bool bBackwardsCompat, float& OutAccumulatedWeight) -> bool
	{
		int32 NumAbsoluteBlends = 0;
		int32 NumSkippedBlends = 0;
		float AccumulatedWeight = 0.f;
		for (int32 NextIndex = StartAtIndex; NextIndex < NumEntries; ++NextIndex)
		{
			const TSharedPtr<FMovieSceneAnimMixerEntry>& NextEntry = FinalEntries[NextIndex];
			if (!EmitterType::CanEmit(*NextEntry))
			{
				continue;
			}
			if (NextEntry->Priority != Priority || NextEntry->bAdditive)
			{
				break;
			}
			const double EntryWeight = bBackwardsCompat ? NextEntry->CombinedWeight : NextEntry->EasingWeight;
			if (!FMath::IsNearlyEqual(AccumulatedWeight, AccumulatedWeight + EntryWeight, KINDA_SMALL_NUMBER))
			{
				++NumAbsoluteBlends;
				AccumulatedWeight += EntryWeight;
			}
			else
			{
				++NumSkippedBlends;
			}
		}

		if (NumAbsoluteBlends + NumSkippedBlends > 1 && !FMath::IsNearlyZero(AccumulatedWeight, KINDA_SMALL_NUMBER))
		{
			OutAccumulatedWeight = AccumulatedWeight;
			return true;
		}
		return false;
	};

	// Helper: append eval + mirror + extraction + space conversion for an entry.
	auto AppendEntryEvaluation = [&](const TSharedPtr<FMovieSceneAnimMixerEntry>& MixerEntry)
	{
		// Pre-bake root motion entries (e.g. layered Control Rigs) read bone[0] from the
		// previous pose to drive their hierarchy; bake accumulated root motion into bone[0]
		// so they see the moved root rather than the identity left by the previous extract.
		// Restricted to component-space-root destinations (RootBone, Component-non-root)
		// since the attribute is in actor-relative space only in those modes.
		// Also skipped when the eval task itself populates the attribute (legacy SwapRootBone
		// override) - the bake's write would just be discarded.
		const bool bHasRootMotionOverride = MixerEntry->RootMotionSettings.IsSet()
			&& MixerEntry->RootMotionSettings->bHasRootMotionOverride;
		const bool bWantsBakedBone = MixerEntry->bPreBakeRootMotion
			&& Context.RootMotion.IsValid()
			&& Context.RootMotion->bComponentSpaceRoot
			&& !MixerEntry->bIsTransition
			&& MixerEntry->MixerLayer.IsValid()
			&& !bHasRootMotionOverride;

		if (bWantsBakedBone)
		{
			Emitter.EmitBakeRootAttributeToBone(Context.RootMotion);
		}

		Emitter.EmitEntry(MixerEntry);

		if (MixerEntry->MirrorTable)
		{
			Emitter.EmitMirror(MixerEntry->MirrorTable);
		}

		if (MixerEntry->RootMotionSettings.IsSet() && !MixerEntry->bIsTransition)
		{
			// Two reasons to skip extraction here:
			//   (a) A legacy root motion override (SwapRootBone on the track/section) has the eval task
			//       populate the RootTransformAttribute directly and zero the root bone, so running extract
			//       would overwrite the correct attribute value with identity.
			//   (b) Entries without a mixer layer are on the backwards-compat path (Animation track +
			//       Control Rig track with the plugin enabled but no Animation Mixer track). In that
			//       configuration, no downstream layer consumes the RootTransformAttribute, and a
			//       subsequent pose producer like a Control Rig layer peeks the top-of-stack pose to
			//       drive its hierarchy -- if we zero bone 0 here, the Control Rig sees an identity root
			//       and its controls stop following the mesh.
			const bool bEvalTaskHandledExtraction = MixerEntry->RootMotionSettings->bHasRootMotionOverride;
			const bool bBackwardsCompat = !MixerEntry->MixerLayer.IsValid();
			if (!bEvalTaskHandledExtraction && !bBackwardsCompat)
			{
				Emitter.EmitExtractRootMotion(MixerEntry->RootMotionSettings->RootMotionSource);
			}
		}

		if (bWantsBakedBone)
		{
			Emitter.EmitResetRootBone();
		}

		if (!Filter.bSkipRootMotionConversion && !MixerEntry->bIsTransition && MixerEntry->RootMotionSettings.IsSet())
		{
			TOptional<FAnimNextConvertRootMotionToWorldSpaceTask> SpaceTask =
				BuildSpaceConversionTask(*MixerEntry, Context, bRootComponentHasKeyedTransform);
			if (SpaceTask.IsSet())
			{
				if (Filter.CaptureAnimSpaceRoot)
				{
					SpaceTask->CaptureAnimSpaceRoot = Filter.CaptureAnimSpaceRoot;
				}
				if (Filter.CaptureAnimSpaceAccumulated)
				{
					SpaceTask->CaptureAnimSpaceAccumulated = Filter.CaptureAnimSpaceAccumulated;
				}
				if (Filter.CaptureRootMotion)
				{
					SpaceTask->CaptureRootMotion = Filter.CaptureRootMotion;
				}
				Emitter.EmitConvertRootMotionToWorldSpace(MoveTemp(SpaceTask.GetValue()));
			}
		}
	};

	// Append the additive task for an entry, plus its un-normalized notify contribution to
	// the current layer (additives are not normalized within priority - matches legacy
	// AdditiveBlendNode bNormalizeAlpha=false).
	auto AppendAdditive = [&](const TSharedPtr<FMovieSceneAnimMixerEntry>& MixerEntry, FNotifyLayerInfo& InNotifyLayer)
	{
		AppendEntryEvaluation(MixerEntry);
		Emitter.EmitApplyAdditive(static_cast<float>(MixerEntry->EasingWeight));
		if (OutNotifyBatches)
		{
			InNotifyLayer.Contributions.Add({MixerEntry, MixerEntry->EasingWeight});
		}
	};

	// Main evaluation loop- two-level: intra-layer, then inter-layer blend.
	for (int32 Index = 0; Index < NumEntries; )
	{
		const TSharedPtr<FMovieSceneAnimMixerEntry>& PeekEntry = FinalEntries[Index];
		const int32 Priority = PeekEntry->Priority;
		const TWeakObjectPtr<UMovieSceneAnimationMixerLayer> Layer = PeekEntry->MixerLayer;
		
		// If users are running animation tracks and control rig with the mixer plugin turned on but without using a mixer track,
		// there will be no 'layer' but we use hardcoded priorities to give the previous behavior. This requires slightly
		// different handling of weights.
		const bool bBackwardsCompat = !Layer.IsValid();

		// ---- Level 1: Intra-layer evaluation ----
		// Produce a single pose on the stack for this priority group.
		double LayerWeight = 1.0;

		// Check if this group has a transition entry
		TSharedPtr<FMovieSceneAnimMixerEntry> TransitionEntry;
		for (int32 ScanIndex = Index; ScanIndex < NumEntries; ++ScanIndex)
		{
			const TSharedPtr<FMovieSceneAnimMixerEntry>& ScanEntry = FinalEntries[ScanIndex];
			if (ScanEntry->Priority != Priority) break;
			if (ScanEntry->bIsTransition && EmitterType::CanEmit(*ScanEntry))
			{
				TransitionEntry = ScanEntry;
				break;
			}
		}

		FNotifyLayerInfo NotifyLayer;

		if (TransitionEntry)
		{
			// Transition: produces a single blended pose from from/to
			AppendEntryEvaluation(TransitionEntry);
			LayerWeight = TransitionEntry->SectionWeight;

			// The transition entry itself has no notifies; fire the from/to sections'
			// notifies weighted by the crossfade alpha.
			if (OutNotifyBatches)
			{
				const double TransitionAlpha = TransitionAlphaByEntry.FindRef(TransitionEntry.Get());

				UMovieSceneAnimTransitionSectionBase* TransitionSection =
					Cast<UMovieSceneAnimTransitionSectionBase>(TransitionEntry->EntityOwner.ResolveObjectPtr());
				if (TransitionSection && TransitionSection->IsValid())
				{
					if (TSharedPtr<FMovieSceneAnimMixerEntry> FromEntry = Mixer.FindEntryByOwner(FObjectKey(TransitionSection->FromSection)))
					{
						NotifyLayer.Contributions.Add({FromEntry, 1.0 - TransitionAlpha});
					}
					if (TSharedPtr<FMovieSceneAnimMixerEntry> ToEntry = Mixer.FindEntryByOwner(FObjectKey(TransitionSection->ToSection)))
					{
						NotifyLayer.Contributions.Add({ToEntry, TransitionAlpha});
					}
				}
			}

			// Process additives at this priority, skip everything else
			for ( ; Index < NumEntries; ++Index)
			{
				const TSharedPtr<FMovieSceneAnimMixerEntry>& MixerEntry = FinalEntries[Index];
				if (MixerEntry->Priority != Priority)
				{
					break;
				}
				if (MixerEntry->bAdditive && EmitterType::CanEmit(*MixerEntry))
				{
					AppendAdditive(MixerEntry, NotifyLayer);
				}
			}
		}
		else
		{
			// Count non-additive entries for weighted average decision
			float AccumulatedGroupWeight = 1.f;
			const bool bNeedsSeparateWeightStack = LookaheadComputeAccumulatedWeight(Index, Priority, bBackwardsCompat, AccumulatedGroupWeight);

			double MaxSectionWeight = 0.0;
			bool bIsFirstAbsoluteBlend = true;

			for ( ; Index < NumEntries; ++Index)
			{
				const TSharedPtr<FMovieSceneAnimMixerEntry>& MixerEntry = FinalEntries[Index];
				if (MixerEntry->Priority != Priority)
				{
					break;
				}

				if (!EmitterType::CanEmit(*MixerEntry))
				{
					continue;
				}

				if (MixerEntry->bAdditive)
				{
					// Additives are applied after the absolute result
					AppendAdditive(MixerEntry, NotifyLayer);
					continue;
				}

				const double IntraWeight = bBackwardsCompat ? MixerEntry->CombinedWeight : MixerEntry->EasingWeight;

				if (bNeedsSeparateWeightStack && FMath::IsNearlyZero(IntraWeight, KINDA_SMALL_NUMBER))
				{
					continue;
				}

				MaxSectionWeight = FMath::Max(MaxSectionWeight, MixerEntry->SectionWeight);

				AppendEntryEvaluation(MixerEntry);

				// Intra-layer blending (weighted average among overlapping sections)
				if (bNeedsSeparateWeightStack)
				{
					if (bIsFirstAbsoluteBlend)
					{
						bIsFirstAbsoluteBlend = false;
						Emitter.EmitBlendOverwriteWithScale(
							static_cast<float>(IntraWeight / AccumulatedGroupWeight));
					}
					else
					{
						Emitter.EmitAccumulateAbsolute(
							static_cast<float>(IntraWeight / AccumulatedGroupWeight));
					}
				}

				// Non-additive entries normalize within their priority group when overlapping
				// (legacy MultiWayBlend bNormalizeAlpha=true); a sole entry contributes at 1.0.
				if (OutNotifyBatches)
				{
					const double NormalizedIntra = bNeedsSeparateWeightStack
						? IntraWeight / AccumulatedGroupWeight
						: 1.0;
					NotifyLayer.Contributions.Add({MixerEntry, NormalizedIntra});
				}
			}

			if (bNeedsSeparateWeightStack)
			{
				Emitter.EmitNormalizeRotations();
				LayerWeight = bBackwardsCompat ? 1.0 : MaxSectionWeight;
			}
			else
			{
				// Single entry: combined weight (easing * section weight) controls
				// the blend with the base/lower layer
				LayerWeight = PeekEntry->CombinedWeight;
			}
		}

		// ---- Level 2: Inter-layer blend ----
		// Blend this layer's result with the base below it on the stack. The base
		// is the consuming pose for normal mixers, or the reference pose pushed at
		// the head of the program for self-contained (bus) programs.

		// Apply decoration-provided layer weight (e.g. from a Layer Weight decoration)
		if (Layer.IsValid() && Context.DecorationLayerWeightMap)
		{
			if (const double* DecWeight = Context.DecorationLayerWeightMap->Find(Layer))
			{
				LayerWeight *= *DecWeight;
			}
		}

		const FLayerBlendTaskBuilder* MaskedLayerBlend = nullptr;
		if (Layer.IsValid() && Context.LayerBlendTaskMap)
		{
			if (const FLayerBlendTaskBuilder* Builder = Context.LayerBlendTaskMap->Find(Layer))
			{
				if (Builder->IsValid())
				{
					MaskedLayerBlend = Builder;
					NotifyLayer.MaskMaxBoneWeight = Builder->MaskMaxBoneWeight;
				}
			}
		}

		if (MaskedLayerBlend)
		{
			Emitter.EmitLayerBlend(*MaskedLayerBlend, LayerWeight);
			Emitter.EmitNormalizeRotations();
		}
		else
		{
			Emitter.EmitBlendTwoPreserveRootMotion(static_cast<float>(LayerWeight));
		}

		if (OutNotifyBatches)
		{
			NotifyLayer.LayerWeight = LayerWeight;
			NotifyLayers.Add(MoveTemp(NotifyLayer));
		}
	}

	// Walk layers top-to-bottom, accumulating Exposure as the product over upper layers of
	// (1 - upper.LayerWeight * upper.MaskMaxBoneWeight). Each contribution's dispatch weight
	// is IntraLayerWeight * LayerWeight * Exposure, gated at ZERO_ANIMWEIGHT_THRESH.
	if (OutNotifyBatches)
	{
		double Exposure = 1.0;
		for (int32 LayerIdx = NotifyLayers.Num() - 1; LayerIdx >= 0; --LayerIdx)
		{
			FNotifyLayerInfo& NotifyLayer = NotifyLayers[LayerIdx];
			for (FNotifyContribution& Contribution : NotifyLayer.Contributions)
			{
				TSharedPtr<FMovieSceneAnimMixerEntry>& Entry = Contribution.Entry;
				if (!Entry || Entry->PendingNotifies.IsEmpty())
				{
					continue;
				}

				const double EffectiveWeight = Contribution.IntraLayerWeight * NotifyLayer.LayerWeight * Exposure;
				if (EffectiveWeight > ZERO_ANIMWEIGHT_THRESH)
				{
					FSequencerMixerPendingNotifyBatch Batch;
					Batch.Notifies = MoveTemp(Entry->PendingNotifies);
					Batch.Weight = static_cast<float>(EffectiveWeight);
					OutNotifyBatches->Add(MoveTemp(Batch));
				}
				else
				{
					Entry->PendingNotifies.Reset();
				}
			}

			Exposure *= FMath::Clamp(1.0 - NotifyLayer.LayerWeight * NotifyLayer.MaskMaxBoneWeight, 0.0, 1.0);
		}
	}

	return true;
}

} // namespace UE::MovieScene


namespace UE::MovieScene
{
	struct FUpdateTaskEntities
	{
		static void ForEachEntity(
			TSharedPtr<FAnimNextEvaluationTask> Task,
			TSharedPtr<FMovieSceneAnimMixerEntry> MixerEntry,
			const FAnimMixerNodeDescPtr* NodeDesc,
			const FMovieSceneRootMotionSettings* RootMotionSettings,
			const double* WeightAndEasings,
			const double* EasingResult,
			const double* WeightResult,
			const FTransform* BoneMatchTransform,
			const FFrameTime* OptEvalTime)
		{
			if (MixerEntry)
			{
				MixerEntry->EvalTask = Task;

				// The anim node backend consumes a description rather than a task. A section that
				// writes one directly is taken as is; a section that only writes a task, which is
				// every third party one, has it wrapped so it still contributes.
				if (NodeDesc && NodeDesc->IsValid())
				{
					MixerEntry->NodeDesc = *NodeDesc;
				}
				else
				{
					// A section that described itself last evaluation and has cleared that since would
					// otherwise keep contributing the description it no longer stands behind.
					if (NodeDesc)
					{
						MixerEntry->NodeDesc.Reset();
					}
					UpgradeLegacyTaskToNodeDesc(Task, MixerEntry->NodeDesc);
				}

				// The Task component holds any FAnimNextEvaluationTask derivative; gate on the
				// runtime type before downcasting since a sibling-type static_cast would be UB.
				MixerEntry->PendingNotifies.Reset();
				if (Task && Task->GetStruct() == FMovieSceneSkeletalAnimationEvaluationTask::StaticStruct())
				{
					FMovieSceneSkeletalAnimationEvaluationTask* AnimTask =
						static_cast<FMovieSceneSkeletalAnimationEvaluationTask*>(Task.Get());
					MixerEntry->PendingNotifies = MoveTemp(AnimTask->AnimationData.PendingNotifies);
				}

				if (MixerEntry->bSkipPoseWeight)
				{
					MixerEntry->CombinedWeight = 1.0;
					MixerEntry->EasingWeight = 1.0;
					MixerEntry->SectionWeight = 1.0;
				}
				else
				{
					const double Combined = WeightAndEasings ? *WeightAndEasings : 1.0;
					MixerEntry->CombinedWeight = Combined;
					MixerEntry->EasingWeight = EasingResult ? *EasingResult : Combined;
					MixerEntry->SectionWeight = WeightResult ? *WeightResult : 1.0;
				}

				if (RootMotionSettings)
				{
					MixerEntry->RootMotionSettings = *RootMotionSettings;

					// Evaluate offset channels from the decoration into RootLocation/RootRotation.
					// The channels are stored as pointers in the settings to avoid using
					// BuiltInComponents::DoubleChannel which clashes with control rig parameters.
					if (OptEvalTime)
					{
						FMovieSceneRootMotionSettings& Settings = *MixerEntry->RootMotionSettings;
						FVector Location = Settings.RootLocation;
						FRotator Rotation = Settings.RootRotation.Rotator();
						const FMovieSceneDoubleChannel* const* Channels = Settings.OffsetChannels;
						if (Channels[0]) { double Val; if (Channels[0]->Evaluate(*OptEvalTime, Val)) { Location.X = Val; } }
						if (Channels[1]) { double Val; if (Channels[1]->Evaluate(*OptEvalTime, Val)) { Location.Y = Val; } }
						if (Channels[2]) { double Val; if (Channels[2]->Evaluate(*OptEvalTime, Val)) { Location.Z = Val; } }
						if (Channels[3]) { double Val; if (Channels[3]->Evaluate(*OptEvalTime, Val)) { Rotation.Roll  = Val; } }
						if (Channels[4]) { double Val; if (Channels[4]->Evaluate(*OptEvalTime, Val)) { Rotation.Pitch = Val; } }
						if (Channels[5]) { double Val; if (Channels[5]->Evaluate(*OptEvalTime, Val)) { Rotation.Yaw   = Val; } }
						Settings.RootLocation = Location;
						Settings.RootRotation = Rotation.Quaternion();
					}
				}

				if (BoneMatchTransform)
				{
					MixerEntry->BoneMatchTransform = *BoneMatchTransform;
				}
				else
				{
					MixerEntry->BoneMatchTransform.Reset();
				}
			}
		}
	};

	struct FEvaluateAnimMixers
	{
		TMap<FMovieSceneAnimMixerKey, TSharedPtr<FMovieSceneAnimMixer>>* Mixers;
		TMap<FObjectKey, TWeakPtr<FMovieSceneMixerRootMotionComponentData>>* RootMotions;
		const UMovieSceneRootMotionSystem* RootMotionSystem;
		const UMovieSceneTransformOriginSystem* TransformOriginSystem;
		UMovieSceneEntitySystemLinker* Linker;
		UMovieSceneAnimMixerSystem* MixerSystem;

		// Layer blend task builders grouped by BoundObjectKey -> {MixerLayer -> Builder}
		TMap<FObjectKey, TMap<TWeakObjectPtr<UMovieSceneAnimationMixerLayer>, FLayerBlendTaskBuilder>> LayerBlendBuilders;

		// Decoration-provided layer weights grouped by BoundObjectKey -> {MixerLayer -> Weight}
		TMap<FObjectKey, TMap<TWeakObjectPtr<UMovieSceneAnimationMixerLayer>, double>> DecorationLayerWeights;

		FEvaluateAnimMixers(TMap<FMovieSceneAnimMixerKey, TSharedPtr<FMovieSceneAnimMixer>>* InMixers, TMap<FObjectKey, TWeakPtr<FMovieSceneMixerRootMotionComponentData>>* InRootMotions, UMovieSceneEntitySystemLinker* InLinker, UMovieSceneAnimMixerSystem* InMixerSystem)
			: Mixers(InMixers)
			, RootMotions(InRootMotions)
			, Linker(InLinker)
			, MixerSystem(InMixerSystem)
		{
			RootMotionSystem = InLinker->FindSystem<UMovieSceneRootMotionSystem>();
			TransformOriginSystem = InLinker->FindSystem<UMovieSceneTransformOriginSystem>();
		}

		void PreTask()
		{
			// Build layer blend task lookup from entities produced by the mask system
			// (or other blend providers).
			FBuiltInComponentTypes* BuiltInComponents = FBuiltInComponentTypes::Get();
			FAnimMixerComponentTypes* AnimMixerComponents = FAnimMixerComponentTypes::Get();
			FEntityTaskBuilder()
			.Read(BuiltInComponents->BoundObjectKey)
			.Read(AnimMixerComponents->MixerLayer)
			.Read(AnimMixerComponents->LayerBlendTask)
			.FilterNone({ BuiltInComponents->Tags.NeedsUnlink })
			.Iterate_PerEntity(&Linker->EntityManager,
				[this](FObjectKey BoundObjectKey, TObjectPtr<UMovieSceneAnimationMixerLayer> MixerLayer, const FLayerBlendTaskBuilder& Builder)
				{
					if (MixerLayer && Builder.IsValid())
					{
						LayerBlendBuilders.FindOrAdd(BoundObjectKey).Add(MixerLayer, Builder);
					}
				}
			);

			// Build decoration layer weight lookup from layer weight section entities.
			// These are tagged with LayerWeight and have their WeightResult evaluated
			// by the standard weight/easing system.
			FEntityTaskBuilder()
			.Read(BuiltInComponents->BoundObjectKey)
			.Read(AnimMixerComponents->MixerLayer)
			.Read(BuiltInComponents->WeightResult)
			.FilterAll({ AnimMixerComponents->Tags.LayerWeight })
			.FilterNone({ BuiltInComponents->Tags.NeedsUnlink })
			.Iterate_PerEntity(&Linker->EntityManager,
				[this](FObjectKey BoundObjectKey, TObjectPtr<UMovieSceneAnimationMixerLayer> MixerLayer, double Weight)
				{
					if (MixerLayer)
					{
						DecorationLayerWeights.FindOrAdd(BoundObjectKey).Add(MixerLayer, Weight);
					}
				}
			);

			// --- Bus evaluation: dependency-ordered pre-evaluation of bus-target mixers ---
			// Skip the full dependency graph build when no bus targets are in use.
			if (HasAnyBusTarget())
			{
				EvaluateBusTargetMixers();
			}
			else
			{
				MixerSystem->ClearBusStorage();
			}
		}

		bool HasAnyBusTarget() const
		{
			for (const auto& MixerPair : *Mixers)
			{
				if (MixerPair.Key.Target.GetPtr<FMovieSceneAnimBusTarget>())
				{
					return true;
				}
			}
			return false;
		}

		void EvaluateBusTargetMixers()
		{
			MixerSystem->ClearBusStorage();

			// Identify objects with bus targets. Their topology caches are marked
			// dirty by the mixer system as bus-target mixers change.
			TSet<FObjectKey> ObjectsWithBusTargets;
			for (const auto& MixerPair : *Mixers)
			{
				if (MixerPair.Key.Target.GetPtr<FMovieSceneAnimBusTarget>())
				{
					ObjectsWithBusTargets.Add(MixerPair.Key.BoundObjectKey);
				}
			}

			MixerSystem->RemoveStaleBusTopologies(ObjectsWithBusTargets);

			for (FObjectKey ObjKey : ObjectsWithBusTargets)
			{
				auto& Cache = MixerSystem->GetOrCreateBusTopology(ObjKey);
				if (Cache.bDirty)
				{
					// Gather owner tracks for this object only when we need to rebuild
					TArray<UMovieSceneAnimationMixerTrack*> ObjectTracks;
					for (const auto& MixerPair : *Mixers)
					{
						if (MixerPair.Key.BoundObjectKey == ObjKey)
						{
							if (TSharedPtr<FMovieSceneAnimMixer> Mixer = MixerPair.Value)
							{
								if (Mixer->OwnerTrack.IsValid())
								{
									ObjectTracks.AddUnique(Mixer->OwnerTrack.Get());
								}
							}
						}
					}
					Cache.EvalOrder = FAnimMixerBusUtils::ComputeBusEvaluationOrder(ObjectTracks);
					Cache.bDirty = false;
				}

				// Build programs and store bus data in cached order
				for (const FName& BusName : Cache.EvalOrder)
				{
					FMovieSceneAnimMixerKey MixerKey;
					MixerKey.BoundObjectKey = ObjKey;
					MixerKey.Target = TInstancedStruct<FMovieSceneAnimBusTarget>::Make(BusName);

					TSharedPtr<FMovieSceneAnimMixer> Mixer = Mixers->FindRef(MixerKey);
					if (!Mixer)
					{
						continue;
					}

					USceneComponent* Component = Cast<USceneComponent>(ObjKey.ResolveObjectPtr());
					TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotion = RootMotions->FindRef(ObjKey).Pin();

					FProgramBuildContext BuildContext;
					BuildContext.RootMotion = RootMotion;
					BuildContext.RootMotionSystem = RootMotionSystem;
					BuildContext.TransformOriginSystem = TransformOriginSystem;
					BuildContext.Linker = Linker;
					BuildContext.Component = Component;
					BuildContext.LayerBlendTaskMap = LayerBlendBuilders.Find(ObjKey);
					BuildContext.DecorationLayerWeightMap = DecorationLayerWeights.Find(ObjKey);

					FProgramBuildFilter BuildFilter;
					BuildFilter.bPushImplicitReferenceBase = true;

					// Notify batches stay on the bus mixer; consuming mixers collect them below.
					Mixer->PendingNotifyBatches.Reset();
					FTaskProgramEmitter Emitter;
					Mixer->EvaluationProgram = BuildProgramFromEntries(Emitter, *Mixer, BuildContext, BuildFilter, &Mixer->PendingNotifyBatches)
						? Emitter.Program
						: nullptr;

					// A bus is published as a tree as well, so a reader on the anim node backend can
					// evaluate it in place rather than replaying a program in a VM of its own.
					UE::MovieScene::FAnimMixerNodeDescPtr BusNodeTree;
					if (ShouldUseAnimOpMixer())
					{
						FDescTreeEmitter DescEmitter;
						if (!BuildFilter.bPushImplicitReferenceBase)
						{
							DescEmitter.SeedBasePose();
						}

						BusNodeTree = BuildProgramFromEntries(DescEmitter, *Mixer, BuildContext, BuildFilter, nullptr)
							? DescEmitter.GetRoot()
							: nullptr;
					}

					// Check root motion per-frame since entries can change. Either form of output is
					// enough to need it, because a bus whose writers all describe themselves produces
					// a tree and no program, and its root motion still has to be written back.
					bool bHasRootMotion = false;
					if ((Mixer->EvaluationProgram || BusNodeTree.IsValid()) && RootMotion)
					{
						for (const TWeakPtr<FMovieSceneAnimMixerEntry>& WeakEntry : Mixer->WeakEntries)
						{
							if (TSharedPtr<FMovieSceneAnimMixerEntry> Entry = WeakEntry.Pin())
							{
								if (Entry->RootMotionSettings.IsSet())
								{
									bHasRootMotion = true;
									break;
								}
								if (UMovieSceneAnimBusSection* BusSection = Cast<UMovieSceneAnimBusSection>(Entry->EntityOwner.ResolveObjectPtr()))
								{
									TSharedPtr<FMovieSceneAnimBusData> BusData = MixerSystem->ReadBusData(ObjKey, BusSection->BusName);
									if (BusData && BusData->bHasRootMotion)
									{
										bHasRootMotion = true;
										break;
									}
								}
							}
						}

						if (bHasRootMotion)
						{
							AActor* Owner = Component ? Component->GetOwner() : nullptr;
							USceneComponent* Root = Owner ? Owner->GetRootComponent() : nullptr;
							const bool bComponentHasKeyedTransform = (Component && RootMotionSystem && RootMotionSystem->IsTransformKeyed(Component));
							const bool bRootComponentHasKeyedTransform = (Root && RootMotionSystem && RootMotionSystem->IsTransformKeyed(Root));
							if (Mixer->EvaluationProgram)
							{
								FAnimNextStoreRootTransformTask StoreTask = FAnimNextStoreRootTransformTask::Make(RootMotion, bComponentHasKeyedTransform, bRootComponentHasKeyedTransform);
								StoreTask.bForceRootBoneDestination = true;
								Mixer->EvaluationProgram->AppendTask(MoveTemp(StoreTask));
							}

							// The tree has to end the same way, or a reader sees root motion the
							// program already wrote back onto the root bone.
							if (BusNodeTree.IsValid() && BusNodeTree->IsValid())
							{
								FMovieSceneStoreRootTransformOpDesc StoreDesc;
								StoreDesc.WeakRootMotionData = RootMotion;
								StoreDesc.bComponentHasKeyedTransform = bComponentHasKeyedTransform;
								StoreDesc.bRootComponentHasKeyedTransform = bRootComponentHasKeyedTransform;
								StoreDesc.bForceRootBoneDestination = true;
								StoreDesc.Input = MoveTemp(*BusNodeTree);

								BusNodeTree = MakeShared<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>>();
								BusNodeTree->InitializeAs<FMovieSceneStoreRootTransformOpDesc>(MoveTemp(StoreDesc));
							}
						}
					}

					// Published as built. A bus is read from inside whichever graph hosts the reading
					// section, on that graph's thread, so the reader is what reconciles this into the
					// tree it already has.
					if (Mixer->EvaluationProgram || BusNodeTree.IsValid())
					{
						TSharedPtr<FMovieSceneAnimBusData> BusData = MakeShared<FMovieSceneAnimBusData>();
						BusData->Program = Mixer->EvaluationProgram;
						BusData->NodeDesc = BusNodeTree;
						BusData->bHasRootMotion = bHasRootMotion;
						MixerSystem->StoreBusData(ObjKey, BusName, BusData);
					}
				}
			}
		}

		// Get an InstanceHandle from the mixer's entries (any valid entry will do).
		// Mixer entities themselves don't carry InstanceHandle - only section entities do.
		static FInstanceHandle GetInstanceHandleFromMixer(const FMovieSceneAnimMixer& Mixer)
		{
			for (const TWeakPtr<FMovieSceneAnimMixerEntry>& WeakEntry : Mixer.WeakEntries)
			{
				if (TSharedPtr<FMovieSceneAnimMixerEntry> Entry = WeakEntry.Pin())
				{
					if (Entry->InstanceHandle.IsValid())
					{
						return Entry->InstanceHandle;
					}
				}
			}
			return FInstanceHandle();
		}

		/** Whether the offset a gap holds was left by a section that places its root in world space. */
		bool IsGapHeldInWorldSpace(const FMovieSceneMixerRootMotionComponentData& RootMotion, const FMovieSceneAnimMixer& Mixer) const
		{
			const UMovieSceneRootMotionSection* Section = RootMotion.WeakRootMotionSection.Get();
			const FInstanceHandle EntryInstanceHandle = GetInstanceHandleFromMixer(Mixer);
			if (!Section || !EntryInstanceHandle.IsValid())
			{
				return false;
			}

			const FFrameTime Time = Linker->GetInstanceRegistry()->GetContext(EntryInstanceHandle).GetTime();
			const FRootMotionAccumulatedOffset* Held = Section->FindAccumulatedOffsetEntryAt(Time);
			UMovieSceneSection* HeldOwner = Held ? Held->OwnerSection.Get() : nullptr;

			const UMovieSceneRootMotionSettingsDecoration* Settings = HeldOwner
				? HeldOwner->FindDecoration<UMovieSceneRootMotionSettingsDecoration>()
				: nullptr;
			return Settings
				&& Settings->RootMotionSpace.GetDefault().Get((uint8)EMovieSceneRootMotionSpace::AnimationSpace) == (uint8)EMovieSceneRootMotionSpace::WorldSpace;
		}

		void ForEachEntity(
			FObjectComponent MeshComponent,
			const TInstancedStruct<FMovieSceneMixedAnimationTarget>& Target,
			TSharedPtr<FAnimNextEvaluationTask>& MixerTask,
			FAnimMixerNodeDescPtr& MixerNodeDesc
			) const
		{
			// Bus-target mixers are handled in EvaluateBusTargetMixers. Their
			// programs are stored in BusStorage, not on the MixerTask entity.
			if (Target.GetPtr<FMovieSceneAnimBusTarget>())
			{
				return;
			}

			TSharedPtr<FMovieSceneAnimMixer> Mixer = Mixers->FindRef(FMovieSceneAnimMixerKey({ MeshComponent.GetObject(), Target }));
			if (!Mixer)
			{
				return;
			}

			USceneComponent* Component = Cast<USceneComponent>(MeshComponent.GetObject());
			TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotion = RootMotions->FindRef(MeshComponent.GetObject()).Pin();

			FProgramBuildContext BuildContext;
			BuildContext.RootMotion = RootMotion;
			BuildContext.RootMotionSystem = RootMotionSystem;
			BuildContext.TransformOriginSystem = TransformOriginSystem;
			BuildContext.Linker = Linker;
			BuildContext.Component = Component;

			// Look up layer blend builders for this bound object
			const TMap<TWeakObjectPtr<UMovieSceneAnimationMixerLayer>, FLayerBlendTaskBuilder>* BlendMap =
				LayerBlendBuilders.Find(MeshComponent.GetObject());
			BuildContext.LayerBlendTaskMap = BlendMap;

			// Look up decoration layer weights for this bound object
			BuildContext.DecorationLayerWeightMap = DecorationLayerWeights.Find(MeshComponent.GetObject());

			// Apply bake filter from the bake target if present.
			FProgramBuildFilter BuildFilter;
			if (const FMovieSceneMixerBakeTarget* BakeTarget = Target.GetPtr<FMovieSceneMixerBakeTarget>())
			{
				if (!BakeTarget->Filter.ExcludeSections.IsEmpty())
				{
					BuildFilter.ExcludeSections = &BakeTarget->Filter.ExcludeSections;
				}
				if (!BakeTarget->Filter.IncludeOnlySections.IsEmpty())
				{
					BuildFilter.IncludeOnly = &BakeTarget->Filter.IncludeOnlySections;
				}
				BuildFilter.MinPriority = BakeTarget->Filter.MinPriority;
				BuildFilter.MaxPriority = BakeTarget->Filter.MaxPriority;
				BuildFilter.bSkipRootMotionConversion = BakeTarget->Filter.bSkipRootMotionConversion;
				BuildFilter.CaptureAnimSpaceRoot = BakeTarget->Filter.CaptureAnimSpaceRoot;
				BuildFilter.CaptureAnimSpaceAccumulated = BakeTarget->Filter.CaptureAnimSpaceAccumulated;
				BuildFilter.CaptureRootMotion = BakeTarget->Filter.CaptureRootMotion;
			}

			// Build program from entries. Gap entries (null EvalTask) are naturally
			// skipped, so this returns null during a full gap.
			Mixer->PendingNotifyBatches.Reset();
			FTaskProgramEmitter Emitter;
			Mixer->EvaluationProgram = BuildProgramFromEntries(Emitter, *Mixer, BuildContext, BuildFilter, &Mixer->PendingNotifyBatches)
				? Emitter.Program
				: nullptr;

			// Forward notify batches from any bus mixers feeding this consuming mixer, scaled
			// by the bus section's CombinedWeight. This does not account for the bus section's
			// layer position or exposure within the consuming mix, which is a deliberate
			// approximation - the bus pose has already been evaluated independently.
			for (const TWeakPtr<FMovieSceneAnimMixerEntry>& WeakEntry : Mixer->WeakEntries)
			{
				TSharedPtr<FMovieSceneAnimMixerEntry> Entry = WeakEntry.Pin();
				if (!Entry)
				{
					continue;
				}
				UMovieSceneAnimBusSection* BusSection = Cast<UMovieSceneAnimBusSection>(Entry->EntityOwner.ResolveObjectPtr());
				if (!BusSection)
				{
					continue;
				}
				FMovieSceneAnimMixerKey BusKey;
				BusKey.BoundObjectKey = MeshComponent.GetObject();
				BusKey.Target = TInstancedStruct<FMovieSceneAnimBusTarget>::Make(BusSection->BusName);
				TSharedPtr<FMovieSceneAnimMixer> BusMixer = Mixers->FindRef(BusKey);
				if (!BusMixer || BusMixer->PendingNotifyBatches.IsEmpty())
				{
					continue;
				}
				const float SectionWeight = static_cast<float>(Entry->CombinedWeight);
				if (SectionWeight <= ZERO_ANIMWEIGHT_THRESH)
				{
					continue;
				}
				for (const FSequencerMixerPendingNotifyBatch& BusBatch : BusMixer->PendingNotifyBatches)
				{
					const float ForwardWeight = BusBatch.Weight * SectionWeight;
					if (ForwardWeight <= ZERO_ANIMWEIGHT_THRESH)
					{
						continue;
					}
					FSequencerMixerPendingNotifyBatch& Forwarded = Mixer->PendingNotifyBatches.AddDefaulted_GetRef();
					Forwarded.Notifies = BusBatch.Notifies;
					Forwarded.Weight = ForwardWeight;
				}
			}

			// Recorded where the program's store step is decided, so the tree can be given the same
			// step further down. Without it the tree extracts root motion and never puts it back.
			TOptional<FMovieSceneStoreRootTransformOpDesc> PendingStoreRoot;

			// The transform that holds the root where the last root-motion section left it, for a tree
			// built on a frame where nothing is driving the root any more.
			TOptional<FTransform> PendingGapTransform;

			// How that transform is carried to where the root renders, when it is held in animation space.
			TOptional<FAnimNextConvertRootMotionToWorldSpaceTask> GapConversion;

			if (RootMotion)
			{
				AActor* Owner = Component ? Component->GetOwner() : nullptr;
				USceneComponent* Root = Owner ? Owner->GetRootComponent() : nullptr;
				const bool bComponentHasKeyedTransform = (Component && RootMotionSystem && RootMotionSystem->IsTransformKeyed(Component));
				const bool bRootComponentHasKeyedTransform = (Root && RootMotionSystem && RootMotionSystem->IsTransformKeyed(Root));

				// Check if any entry produces root motion. If none do, this is a
				// gap (either full - no real entries at all, or soft - only non-root-motion
				// sections like facial are active). In either case, apply the persisted
				// gap transform if configured.
				bool bAnyEntryHasRootMotion = false;
				for (const TWeakPtr<FMovieSceneAnimMixerEntry>& WeakEntry : Mixer->WeakEntries)
				{
					if (TSharedPtr<FMovieSceneAnimMixerEntry> Entry = WeakEntry.Pin())
					{
						if (Entry->RootMotionSettings.IsSet())
						{
							bAnyEntryHasRootMotion = true;
							break;
						}
						// Check if this entry is a bus section whose source has root motion
						if (UMovieSceneAnimBusSection* BusSection = Cast<UMovieSceneAnimBusSection>(Entry->EntityOwner.ResolveObjectPtr()))
						{
							TSharedPtr<FMovieSceneAnimBusData> BusData = MixerSystem->ReadBusData(MeshComponent.GetObject(), BusSection->BusName);
							if (BusData && BusData->bHasRootMotion)
							{
								bAnyEntryHasRootMotion = true;
								break;
							}
						}
					}
				}

				const bool bPersistGap = RootMotion->GapBehavior == EMovieSceneRootMotionGapBehavior::PersistPreviousTransform;
				const bool bActorTransformKeyed = bRootComponentHasKeyedTransform
					&& RootMotion->RootDestination == EMovieSceneRootMotionDestination::Actor;

				// A world space section places the root without the actor's transform, so the transform it leaves
				// held is not anchored to the actor's transform track either.
				const bool bHeldInWorldSpace = !bAnyEntryHasRootMotion && bActorTransformKeyed && bPersistGap
					&& IsGapHeldInWorldSpace(*RootMotion, *Mixer);

				if (!bAnyEntryHasRootMotion && bActorTransformKeyed && !bHeldInWorldSpace)
				{
					// The actor's transform comes from its transform track, which reaches the actor only through the root
					// written here, so the root is written whether or not an offset is held. A held offset is anchored to
					// the track's value as it is evaluated; otherwise the root is the track's value.
					FTransform AnimSpaceGapTransform = FTransform::Identity;
					if (bPersistGap)
					{
						UMovieSceneRootMotionSection* Section = RootMotion->WeakRootMotionSection.Get();
						const FInstanceHandle EntryInstanceHandle = GetInstanceHandleFromMixer(*Mixer);
						if (Section && EntryInstanceHandle.IsValid())
						{
							const FMovieSceneContext& Context = Linker->GetInstanceRegistry()->GetContext(EntryInstanceHandle);
							AnimSpaceGapTransform = Section->GetAnimSpaceAccumulatedOffsetAt(Context.GetTime());
						}
					}

					if (!Mixer->EvaluationProgram)
					{
						Mixer->EvaluationProgram = MakeShared<UE::UAF::FEvaluationProgram>();
					}
					Mixer->EvaluationProgram->AppendTask(
						FAnimNextSetRootTransformAttributeTask::Make(AnimSpaceGapTransform));
					PendingGapTransform = AnimSpaceGapTransform;

					if (!BuildFilter.bSkipRootMotionConversion)
					{
						GapConversion = FAnimNextConvertRootMotionToWorldSpaceTask::Make(RootMotion, FTransform::Identity, FTransform::Identity, FVector::ZeroVector,
							FAnimNextConvertRootMotionToWorldSpaceTask::ESpaceConversions::ComponentToActorRotation
							| FAnimNextConvertRootMotionToWorldSpaceTask::ESpaceConversions::AnimationToWorld);
						GapConversion->CaptureAnimSpaceRoot = BuildFilter.CaptureAnimSpaceRoot;
						GapConversion->CaptureAnimSpaceAccumulated = BuildFilter.CaptureAnimSpaceAccumulated;
						GapConversion->CaptureRootMotion = BuildFilter.CaptureRootMotion;
						Mixer->EvaluationProgram->AppendTask(CopyTemp(GapConversion.GetValue()));
					}
				}
				else if (!bAnyEntryHasRootMotion && bPersistGap)
				{
					UMovieSceneRootMotionSection* Section = RootMotion->WeakRootMotionSection.Get();
					FInstanceHandle EntryInstanceHandle = GetInstanceHandleFromMixer(*Mixer);
					if (Section && EntryInstanceHandle.IsValid())
					{
						const FMovieSceneContext& Context = Linker->GetInstanceRegistry()->GetContext(EntryInstanceHandle);
						FTransform GapTransform = Section->GetAccumulatedOffsetAt(Context.GetTime());

						// The actor's transform reaches it only through the root written here, so a held world space
						// transform is written even at the origin.
						if (bHeldInWorldSpace || !GapTransform.Equals(FTransform::Identity))
						{
							if (!Mixer->EvaluationProgram)
							{
								Mixer->EvaluationProgram = MakeShared<UE::UAF::FEvaluationProgram>();
							}
							// Set the cached gap transform directly as the root motion
							// attribute. The value is already in post-conversion world
							// space from the trajectory cache.
							Mixer->EvaluationProgram->AppendTask(
								FAnimNextSetRootTransformAttributeTask::Make(GapTransform));

							// The tree holds the pose the same way, or a sequence whose root motion has
							// stopped snaps back to the origin on the node backend.
							PendingGapTransform = GapTransform;
						}
					}
				}

				// Either form of output needs the root written back, and the tree can exist on a frame
				// where no entry produced a task, so this is not gated on the program.
				{
					// Skip the store task during bake - bake captures the root
					// motion attribute directly from the result keyframe.
					if (!Target.GetPtr<FMovieSceneMixerBakeTarget>())
					{
						const bool bForceRootBone = UMovieSceneAnimMixerSystem::IsForceRootBoneDestinationScopeActive();

						if (Mixer->EvaluationProgram)
						{
							FAnimNextStoreRootTransformTask StoreTask = FAnimNextStoreRootTransformTask::Make(RootMotion, bComponentHasKeyedTransform, bRootComponentHasKeyedTransform);
							if (bForceRootBone)
							{
								StoreTask.bForceRootBoneDestination = true;
							}
							Mixer->EvaluationProgram->AppendTask(MoveTemp(StoreTask));
						}

						FMovieSceneStoreRootTransformOpDesc StoreDesc;
						StoreDesc.WeakRootMotionData = RootMotion;
						StoreDesc.bComponentHasKeyedTransform = bComponentHasKeyedTransform;
						StoreDesc.bRootComponentHasKeyedTransform = bRootComponentHasKeyedTransform;
						StoreDesc.bForceRootBoneDestination = bForceRootBone;
						PendingStoreRoot = MoveTemp(StoreDesc);
					}
				}
			}

			if (Mixer->EvaluationProgram)
			{
				if (!MixerTask.IsValid())
				{
					MixerTask = MakeShared<FAnimNextExecuteProgramTask>();
				}
				TSharedPtr<FAnimNextExecuteProgramTask> EvalProgramTask = StaticCastSharedPtr<FAnimNextExecuteProgramTask>(MixerTask);
				EvalProgramTask->Program = Mixer->EvaluationProgram;
			}
			else
			{
				MixerTask = nullptr;
			}

			// Publish the same arrangement as a node tree so a target can consume either form, and
			// so the two can be compared against each other on identical content. Which of the two a
			// target reads is the target's own decision, and a tree nothing reads costs only its build.
			if (ShouldUseAnimOpMixer())
			{
				// A tree carries its base as a node where a program relies on whoever runs it having
				// pushed one first. Where the program pushes its own, the tree must not add a second
				// or the arrangement gains a blend the program does not have.
				FDescTreeEmitter DescEmitter;
				if (!BuildFilter.bPushImplicitReferenceBase)
				{
					DescEmitter.SeedBasePose();
				}

				FAnimMixerNodeDescPtr NewTree = BuildProgramFromEntries(DescEmitter, *Mixer, BuildContext, BuildFilter, nullptr)
					? DescEmitter.GetRoot()
					: nullptr;

				// Walks the finished tree, since only that walk knows which contribution a description ended up under.
				// A store's layout is a UObject, so binding waits for the game thread. The mix task only runs
				// elsewhere when the node path was switched on after it was scheduled, and an unbound tree still
				// carries this evaluation's values as its constants.
				if (NewTree.IsValid() && IsInGameThread())
				{
					BindMixerValues(*Mixer, *NewTree);
				}

				// The program ends by writing root motion back onto the root bone, and the tree has
				// to end the same way or it extracts the motion and never puts it back. Applied
				// before reconciling, so both trees have the same shape.
				// Nothing is driving the root this frame, so the tree carries the transform that holds
				// it where the last section left it.
				if (PendingGapTransform.IsSet())
				{
					const bool bHasTree = NewTree.IsValid() && NewTree->IsValid();

					// A gap with no entry at all produces no tree to wrap. The task backend makes an
					// empty program for that case, so the tree is the transform over its own base pose.
					// Without this the injection target, which publishes only the tree, loses the root
					// and the character returns to the origin.
					if (bHasTree || !BuildFilter.bPushImplicitReferenceBase)
					{
						FMovieSceneSetRootTransformAttributeOpDesc GapDesc;
						GapDesc.Transform = PendingGapTransform.GetValue();

						if (bHasTree)
						{
							GapDesc.Input = MoveTemp(*NewTree);
						}
						else
						{
							FMovieSceneMixerBasePoseDesc BasePose;
							BasePose.bAdoptsIncomingPose = true;
							GapDesc.Input.InitializeAs<FMovieSceneMixerBasePoseDesc>(MoveTemp(BasePose));
						}

						NewTree = MakeShared<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>>();
						NewTree->InitializeAs<FMovieSceneSetRootTransformAttributeOpDesc>(MoveTemp(GapDesc));

						if (GapConversion.IsSet())
						{
							FMovieSceneConvertRootMotionToWorldSpaceOpDesc ConvertDesc =
								FDescTreeEmitter::MakeConvertRootMotionToWorldSpaceDesc(GapConversion.GetValue());
							ConvertDesc.Input = MoveTemp(*NewTree);

							NewTree = MakeShared<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>>();
							NewTree->InitializeAs<FMovieSceneConvertRootMotionToWorldSpaceOpDesc>(MoveTemp(ConvertDesc));
						}
					}
				}

				if (PendingStoreRoot.IsSet() && NewTree.IsValid() && NewTree->IsValid())
				{
					FMovieSceneStoreRootTransformOpDesc StoreDesc = PendingStoreRoot.GetValue();
					StoreDesc.Input = MoveTemp(*NewTree);

					NewTree = MakeShared<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>>();
					NewTree->InitializeAs<FMovieSceneStoreRootTransformOpDesc>(MoveTemp(StoreDesc));
				}

				// Published as built and never written again. Each consumer reconciles it into the tree
				// its nodes read, on the thread those nodes update on, so nothing here has to wait for
				// an animation worker or a UAF module to finish with the last one.
				MixerNodeDesc = MoveTemp(NewTree);
			}
			else
			{
				MixerNodeDesc.Reset();
			}
		}
	};
}

FAnimNextBlendTwoKeyframesPreserveRootMotionTask FAnimNextBlendTwoKeyframesPreserveRootMotionTask::Make(float InterpolationAlpha)
{
	FAnimNextBlendTwoKeyframesPreserveRootMotionTask Task;
	Task.InterpolationAlpha = InterpolationAlpha;
	return Task;
}

void FAnimNextBlendTwoKeyframesPreserveRootMotionTask::Execute(UE::UAF::FEvaluationVM& VM) const
{
	using namespace UE::UAF;
	using namespace UE::MovieScene;

	const UE::Anim::FAttributeId RootMotionDeltaAttributeId(UE::Anim::IAnimRootMotionProvider::AttributeName, FCompactPoseBoneIndex(0));

	const FAnimMixerComponentTypes* AnimMixerComponents = FAnimMixerComponentTypes::Get();

	TOptional<FTransform> OverrideRootTransform;
	TOptional<float>      OverrideRootWeight;
	TOptional<FTransform> OverrideRootDeltaTransform;
	bool                  bIsAuthoritative = false;

	// This task is used to perform a two way blend between 2 poses without blending root motion attributes
	//    if they do not exist in either pose. By default these attributes would blend with the identity matrix
	//    in a way that would cause undesirable effects when blending sequencer's pose with the incoming pose
	//    from the upstream graph.

	//        [ Sequencer pose A           ]  [ Sequencer poseB            ]
	//        |    + RootMotionTransform   |  |                            |
	//        [____________________________]  [____________________________]
	//                                 \           /
	//                                  \  Blend  /
	//                                   \       /
	//                                    \     /
	//                                     \   /
	//                                      \ /
	//                       [ Final Sequencer Pose       ]           [ Upstream pose (locomotion) ]
	//                       |  + RootMotionTransform     |           |    + RootMotionDelta       |
	//                       [____________________________]           [____________________________]
	//                                                    \           /
	//                                                     \  Blend  /
	//                                                      \       /
	//                                                       \     /
	//                                                        \   /
	//                                                         \ /
	//                                           [ Final Pose               ]
	//                                           |    + RootMotionTransform |
	//                                           |    + RootMotionDelta     |
	//                                           [__________________________]
	// From this final pose, FAnimNextStoreRootTransformTask is able to accurately read both Sequencer's desired world space
	//    root transform, its desired weight, and the incoming desired root motion delta from locomotion. It can then blend
	//    all these things together to form the final root motion delta which can be consumed by external systems like Mover
	//
	// If there are competing sources of Sequencer root motion, one may be authoritative, so blending will also be skipped
	//    in this case, but only for the RootMotionTransform, since Sequencer doesn't directly write to RootMotionDelta

	{
		const TUniquePtr<FKeyframeState>* KeyframeA = VM.PeekValue<TUniquePtr<FKeyframeState>>(KEYFRAME_STACK_NAME, 0);
		const TUniquePtr<FKeyframeState>* KeyframeB = VM.PeekValue<TUniquePtr<FKeyframeState>>(KEYFRAME_STACK_NAME, 1);
		if (KeyframeA && KeyframeB)
		{
			UE::Anim::FStackAttributeContainer& AttributesA = (*KeyframeA)->Attributes;
			UE::Anim::FStackAttributeContainer& AttributesB = (*KeyframeB)->Attributes;

			const FTransformAnimationAttribute* RootMotionTransformA = AttributesA.Find<FTransformAnimationAttribute>(AnimMixerComponents->RootTransformAttributeId);
			const FTransformAnimationAttribute* RootMotionDeltaA     = AttributesA.Find<FTransformAnimationAttribute>(RootMotionDeltaAttributeId);
			const FIntegerAnimationAttribute* RootMotionIsAuthoritativeA = AttributesA.Find<FIntegerAnimationAttribute>(AnimMixerComponents->RootTransformIsAuthoritativeAttributeId);

			const FTransformAnimationAttribute* RootMotionTransformB = AttributesB.Find<FTransformAnimationAttribute>(AnimMixerComponents->RootTransformAttributeId);
			const FTransformAnimationAttribute* RootMotionDeltaB     = AttributesB.Find<FTransformAnimationAttribute>(RootMotionDeltaAttributeId);
			const FIntegerAnimationAttribute* RootMotionIsAuthoritativeB = AttributesB.Find<FIntegerAnimationAttribute>(AnimMixerComponents->RootTransformIsAuthoritativeAttributeId);

			// If Keyframe A is authoritative, or there is no transform from B, preserve only A. Otherwise it would be blended with identity, or non-authoritative source of root motion.
			const bool bAIsAuthoritative = RootMotionTransformA && RootMotionIsAuthoritativeA && !RootMotionIsAuthoritativeB;
			const bool bPreserveTransformA =  bAIsAuthoritative || (RootMotionTransformA && !RootMotionTransformB);

			// Only preserve the transform from B if it is authoritative.
			const bool bPreserveTransformB = RootMotionTransformB && RootMotionIsAuthoritativeB && !RootMotionIsAuthoritativeA;
			
			if (bPreserveTransformA)
			{
				OverrideRootTransform = RootMotionTransformA->Value;
			}
			else if (bPreserveTransformB)
			{
				OverrideRootTransform = RootMotionTransformB->Value;
			}
			
			if (!RootMotionDeltaA && RootMotionDeltaB)
			{
				// Preserve root motion *delta* from B if it's not in A (ie, don't blend it with identity!)
				OverrideRootDeltaTransform = RootMotionDeltaB->Value;
			}

			bIsAuthoritative = RootMotionIsAuthoritativeA || RootMotionIsAuthoritativeB;
		}
	}

	// Do the actual blend
	FAnimNextBlendTwoKeyframesTask::Execute(VM);

	if (OverrideRootTransform || OverrideRootDeltaTransform)
	{
		TUniquePtr<FKeyframeState> Keyframe;
		if (VM.PopValue(KEYFRAME_STACK_NAME, Keyframe) && Keyframe)
		{
			if (OverrideRootTransform)
			{
				Keyframe->Attributes.FindOrAdd<FTransformAnimationAttribute>(AnimMixerComponents->RootTransformAttributeId)->Value
					= OverrideRootTransform.GetValue();
			}
			if (OverrideRootDeltaTransform)
			{
				Keyframe->Attributes.FindOrAdd<FTransformAnimationAttribute>(RootMotionDeltaAttributeId)->Value
					= OverrideRootDeltaTransform.GetValue();
			}
			if (bIsAuthoritative)
			{
				Keyframe->Attributes.FindOrAdd<FIntegerAnimationAttribute>(AnimMixerComponents->RootTransformIsAuthoritativeAttributeId)->Value
					= 1;
			}

			VM.PushValue(KEYFRAME_STACK_NAME, MoveTemp(Keyframe));
		}
	}
}


FMovieSceneAccumulateAbsoluteBlendTask FMovieSceneAccumulateAbsoluteBlendTask::Make(float ScaleFactor)
{
	FMovieSceneAccumulateAbsoluteBlendTask Task;
	Task.ScaleFactor = ScaleFactor;

	return Task;
}

namespace UE::MovieScene::BlendTaskUtils
{
	// Scaling a rotation as four numbers rather than as a rotation, so the weight survives until the
	// whole average has been summed. Mirrors what the anim op backend does with the same values.
	static FTransform ScaleRootTransform(const FTransform& In, float Scale)
	{
		return In * ScalarRegister(Scale);
	}

	// Sums a weighted contribution onto a running total, taking the rotation the short way round.
	static FTransform AccumulateRootTransform(const FTransform& Total, const FTransform& In, float Scale)
	{
		FTransform Out = Total;
		Out.AccumulateWithShortestRotation(In, ScalarRegister(Scale));
		return Out;
	}

	static bool ReadRootTransform(const UE::UAF::FKeyframeState& Keyframe, FTransform& OutValue)
	{
		const FAnimMixerComponentTypes* AnimMixerComponents = FAnimMixerComponentTypes::Get();
		if (const FTransformAnimationAttribute* Found =
				Keyframe.Attributes.Find<FTransformAnimationAttribute>(AnimMixerComponents->RootTransformAttributeId))
		{
			OutValue = Found->Value;
			return true;
		}

		return false;
	}

	static void WriteRootTransform(UE::UAF::FKeyframeState& Keyframe, const FTransform& Value)
	{
		const FAnimMixerComponentTypes* AnimMixerComponents = FAnimMixerComponentTypes::Get();
		if (FTransformAnimationAttribute* Attribute =
				Keyframe.Attributes.FindOrAdd<FTransformAnimationAttribute>(AnimMixerComponents->RootTransformAttributeId))
		{
			Attribute->Value = Value;
		}
	}
}

void FMovieSceneNormalizeRotationsWithRootMotionTask::Execute(UE::UAF::FEvaluationVM& VM) const
{
	using namespace UE::UAF;
	using namespace UE::MovieScene::BlendTaskUtils;

	FAnimNextNormalizeKeyframeRotationsTask().Execute(VM);

	TUniquePtr<FKeyframeState>* Keyframe = VM.PeekValueMutable<TUniquePtr<FKeyframeState>>(KEYFRAME_STACK_NAME, 0);
	if (!Keyframe || !Keyframe->IsValid())
	{
		return;
	}

	FTransform Root;
	if (!ReadRootTransform(**Keyframe, Root))
	{
		return;
	}

	// The average summed rotations as four numbers, so this is where the result becomes a rotation
	// again. Left as it is, the length the summing gave it would scale the character by it.
	FQuat Rotation = Root.GetRotation();
	if (Rotation.SizeSquared() > SMALL_NUMBER)
	{
		Rotation.Normalize();
	}
	else
	{
		Rotation = FQuat::Identity;
	}

	Root.SetRotation(Rotation);
	WriteRootTransform(**Keyframe, Root);
}

FMovieSceneBlendOverwriteAbsoluteTask FMovieSceneBlendOverwriteAbsoluteTask::Make(float InScaleFactor)
{
	FMovieSceneBlendOverwriteAbsoluteTask Task;
	Task.ScaleFactor = InScaleFactor;
	return Task;
}

void FMovieSceneBlendOverwriteAbsoluteTask::Execute(UE::UAF::FEvaluationVM& VM) const
{
	using namespace UE::UAF;
	using namespace UE::MovieScene::BlendTaskUtils;

	TUniquePtr<FKeyframeState>* Keyframe = VM.PeekValueMutable<TUniquePtr<FKeyframeState>>(KEYFRAME_STACK_NAME, 0);

	FTransform SourceRoot = FTransform::Identity;
	bool bHasRoot = false;
	if (Keyframe && Keyframe->IsValid())
	{
		bHasRoot = ReadRootTransform(**Keyframe, SourceRoot);
	}

	FAnimNextBlendOverwriteKeyframeWithScaleTask::Make(ScaleFactor).Execute(VM);

	if (!bHasRoot)
	{
		return;
	}

	TUniquePtr<FKeyframeState>* Result = VM.PeekValueMutable<TUniquePtr<FKeyframeState>>(KEYFRAME_STACK_NAME, 0);
	if (Result && Result->IsValid())
	{
		WriteRootTransform(**Result, ScaleRootTransform(SourceRoot, ScaleFactor));
	}
}

void FMovieSceneAccumulateAbsoluteBlendTask::Execute(UE::UAF::FEvaluationVM& VM) const
{
	using namespace UE::UAF;
	using namespace UE::MovieScene::BlendTaskUtils;

	// Pop our top two poses, we'll re-use the top keyframe for our result

	TUniquePtr<FKeyframeState> KeyframeA;
	if (!VM.PopValue(KEYFRAME_STACK_NAME, KeyframeA))
	{
		// We have no inputs, nothing to do
		return;
	}

	TUniquePtr<FKeyframeState> KeyframeB;
	if (!VM.PopValue(KEYFRAME_STACK_NAME, KeyframeB))
	{
		// We have a single input, leave it on top of the stack
		VM.PushValue(KEYFRAME_STACK_NAME, MoveTemp(KeyframeA));
		return;
	}

	if (EnumHasAnyFlags(VM.GetFlags(), EEvaluationFlags::Bones))
	{
		check(KeyframeA->Pose.GetNumBones() == KeyframeB->Pose.GetNumBones());

		BlendAddWithScale(KeyframeB->Pose.LocalTransforms.GetView(), KeyframeA->Pose.LocalTransforms.GetConstView(), ScaleFactor);
	}

	if (EnumHasAnyFlags(VM.GetFlags(), EEvaluationFlags::Curves))
	{
		KeyframeB->Curves.Accumulate(KeyframeA->Curves, ScaleFactor);
	}

	if (EnumHasAnyFlags(VM.GetFlags(), EEvaluationFlags::Attributes))
	{
		// The generic accumulation renormalises the root rotation at every step, which biases the
		// average toward whichever contributor arrived first, so the root is summed by hand and left
		// unnormalised for the normalize step that closes the run.
		FTransform TotalRoot = FTransform::Identity;
		FTransform AddedRoot = FTransform::Identity;
		const bool bHasTotalRoot = ReadRootTransform(*KeyframeB, TotalRoot);
		const bool bHasAddedRoot = ReadRootTransform(*KeyframeA, AddedRoot);

		UE::Anim::Attributes::AccumulateAttributes(KeyframeA->Attributes, KeyframeB->Attributes, ScaleFactor, AAT_None);

		if (bHasTotalRoot && bHasAddedRoot)
		{
			WriteRootTransform(*KeyframeB, AccumulateRootTransform(TotalRoot, AddedRoot, ScaleFactor));
		}
		else if (bHasAddedRoot)
		{
			WriteRootTransform(*KeyframeB, ScaleRootTransform(AddedRoot, ScaleFactor));
		}
		else if (bHasTotalRoot)
		{
			WriteRootTransform(*KeyframeB, TotalRoot);
		}
	}

	VM.PushValue(KEYFRAME_STACK_NAME, MoveTemp(KeyframeB));
}

UMovieSceneAnimMixerSystem::UMovieSceneAnimMixerSystem(const FObjectInitializer& ObjInit)
	: Super(ObjInit)
{
	using namespace UE::MovieScene;

	FAnimMixerComponentTypes* AnimMixerComponents = FAnimMixerComponentTypes::Get();
	RelevantComponent = AnimMixerComponents->Task;
	Phase = ESystemPhase::Instantiation | ESystemPhase::Scheduling | ESystemPhase::Finalization;
	SystemCategories = EEntitySystemCategory::BlenderSystems;

	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		FBuiltInComponentTypes* BuiltInComponents = FBuiltInComponentTypes::Get();

		DefineImplicitPrerequisite(UMovieSceneCachePreAnimatedStateSystem::StaticClass(), GetClass());
		DefineImplicitPrerequisite(UMovieSceneGenericBoundObjectInstantiator::StaticClass(), GetClass());
		DefineImplicitPrerequisite(UMovieSceneBoundSceneComponentInstantiator::StaticClass(), GetClass());
		DefineImplicitPrerequisite(UWeightAndEasingEvaluatorSystem::StaticClass(), GetClass());
		DefineImplicitPrerequisite(UMovieSceneComponentTransformSystem::StaticClass(), GetClass());
		DefineImplicitPrerequisite(UMovieSceneTransformOriginSystem::StaticClass(), GetClass());
		DefineImplicitPrerequisite(UByteChannelEvaluatorSystem::StaticClass(), GetClass());
		DefineComponentConsumer(GetClass(), BuiltInComponents->BoundObjectKey);
		DefineComponentConsumer(GetClass(), BuiltInComponents->BoundObject);
		DefineComponentConsumer(GetClass(), AnimMixerComponents->Task);
		DefineComponentConsumer(GetClass(), AnimMixerComponents->NodeDesc);
		DefineComponentConsumer(GetClass(), AnimMixerComponents->Target);
		DefineComponentConsumer(GetClass(), AnimMixerComponents->Priority);
		DefineComponentConsumer(GetClass(), AnimMixerComponents->MirrorTable);
		DefineComponentProducer(GetClass(), AnimMixerComponents->MixerTask);
		DefineComponentProducer(GetClass(), AnimMixerComponents->MixerNodeDesc);
	}
}

TSharedPtr<FMovieSceneMixerRootMotionComponentData> UMovieSceneAnimMixerSystem::FindRootMotion(FObjectKey InObject) const
{
	TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotion = RootMotionByObject.FindRef(InObject).Pin();
	if (RootMotion)
	{
		return RootMotion;
	}
	
	if (USceneComponent* SceneComponent = Cast<USceneComponent>(InObject.ResolveObjectPtr()))
	{
		AActor* Actor = SceneComponent ? SceneComponent->GetOwner() : nullptr;
		if (!Actor || SceneComponent != Actor->GetRootComponent())
		{
			return nullptr;
		}

		FObjectKey ActorKey(Actor);
		for (auto It = ActorToRootMotion.CreateConstKeyIterator(ActorKey); It; ++It)
		{
			TSharedPtr<FMovieSceneMixerRootMotionComponentData> ThisRootMotion = It.Value().Pin();
			if (ThisRootMotion && ThisRootMotion->RootDestination == EMovieSceneRootMotionDestination::Actor)
			{
				return ThisRootMotion;
			}
		}
	}
	return nullptr;
}

void UMovieSceneAnimMixerSystem::UpdateRootMotionOffset(UObject* InObject)
{
	TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotion = FindRootMotion(FObjectKey(InObject));
	if (!RootMotion)
	{
		// FindRootMotion is keyed by component, so resolve an actor down to its root component.
		if (const AActor* Actor = Cast<AActor>(InObject))
		{
			if (USceneComponent* RootComponent = Actor->GetRootComponent())
			{
				RootMotion = FindRootMotion(FObjectKey(RootComponent));
			}
		}
	}

	if (RootMotion)
	{
		RootMotion->UpdateActorTransformBaseline();
	}
}

TSharedPtr<FMovieSceneAnimMixer> UMovieSceneAnimMixerSystem::FindMixer(const FMovieSceneAnimMixerKey& InKey) const
{
	return Mixers.FindRef(InKey);
}

TArray<FSequencerMixerPendingNotifyBatch> UMovieSceneAnimMixerSystem::ConsumeMixerNotifyBatches(
	UMovieSceneEntitySystemLinker* Linker,
	UObject* BoundObject,
	const TInstancedStruct<FMovieSceneMixedAnimationTarget>& Target)
{
	if (!Linker)
	{
		return {};
	}
	UMovieSceneAnimMixerSystem* MixerSystem = Linker->FindSystem<UMovieSceneAnimMixerSystem>();
	if (!MixerSystem)
	{
		return {};
	}
	TSharedPtr<FMovieSceneAnimMixer> Mixer = MixerSystem->FindMixer(FMovieSceneAnimMixerKey({ FObjectKey(BoundObject), Target }));
	if (!Mixer)
	{
		return {};
	}
	return MoveTemp(Mixer->PendingNotifyBatches);
}

UMovieSceneAnimationMixerLayer* UMovieSceneAnimMixerSystem::FindMixerLayer(
	TFunctionRef<bool(UMovieSceneAnimationMixerLayer*)> Predicate) const
{
	for (const auto& [Key, Mixer] : Mixers)
	{
		if (!Mixer)
		{
			continue;
		}
		UMovieSceneAnimationMixerTrack* MixerTrack = Mixer->OwnerTrack.Get();
		if (!MixerTrack)
		{
			continue;
		}
		for (UMovieSceneAnimationMixerLayer* Layer : MixerTrack->GetLayers())
		{
			if (Layer && Predicate(Layer))
			{
				return Layer;
			}
		}
	}
	return nullptr;
}

void UMovieSceneAnimMixerSystem::AssignRootMotion(FObjectKey InObject, TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotion)
{
	if (RootMotion)
	{
		RootMotionByObject.Add(InObject, RootMotion);
		USceneComponent* SceneComponent = Cast<USceneComponent>(InObject.ResolveObjectPtr());
		AActor* Actor = SceneComponent ? SceneComponent->GetOwner() : nullptr;
		if (Actor && !ActorToRootMotion.FindPair(Actor, RootMotion))
		{
			ActorToRootMotion.Add(Actor, RootMotion);
		}
	}
	else
	{
		RootMotionByObject.Remove(InObject);
	}
}

void UMovieSceneAnimMixerSystem::PreInitializeAllRootMotion()
{
	for (auto It = RootMotionByObject.CreateIterator(); It; ++It)
	{
		TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotion = It.Value().Pin();
		if (RootMotion)
		{
			RootMotion->bActorTransformSet = false;
		}
	}
}

UMovieSceneAnimMixerSystem::FBusTopologyCache& UMovieSceneAnimMixerSystem::GetOrCreateBusTopology(FObjectKey ObjectKey)
{
	return BusTopologyByObject.FindOrAdd(ObjectKey);
}

namespace UE::MovieScene::Private
{
	// Game-thread-only counter - all mixer program building happens on the game thread.
	static int32 GForceRootBoneDestinationScopeCount = 0;
}

void UMovieSceneAnimMixerSystem::PushForceRootBoneDestinationScope()
{
	check(IsInGameThread());
	++UE::MovieScene::Private::GForceRootBoneDestinationScopeCount;
}

void UMovieSceneAnimMixerSystem::PopForceRootBoneDestinationScope()
{
	check(IsInGameThread());
	check(UE::MovieScene::Private::GForceRootBoneDestinationScopeCount > 0);
	--UE::MovieScene::Private::GForceRootBoneDestinationScopeCount;
}

bool UMovieSceneAnimMixerSystem::IsForceRootBoneDestinationScopeActive()
{
	return UE::MovieScene::Private::GForceRootBoneDestinationScopeCount > 0;
}

void UMovieSceneAnimMixerSystem::RemoveStaleBusTopologies(const TSet<FObjectKey>& ActiveObjects)
{
	for (auto It = BusTopologyByObject.CreateIterator(); It; ++It)
	{
		if (!ActiveObjects.Contains(It.Key()))
		{
			It.RemoveCurrent();
		}
	}
}

void UMovieSceneAnimMixerSystem::InitializeAllRootMotion()
{
	for (auto It = RootMotionByObject.CreateIterator(); It; ++It)
	{
		TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotion = It.Value().Pin();
		if (RootMotion)
		{
			RootMotion->Initialize();
		}
	}
}

void UMovieSceneAnimMixerSystem::StoreBusData(FObjectKey BoundObject, FName BusName, TSharedPtr<FMovieSceneAnimBusData> Data)
{
	FMovieSceneAnimBusStorageKey Key;
	Key.BoundObjectKey = BoundObject;
	Key.BusName = BusName;

	BusStorage.Add(Key, MoveTemp(Data));
}

TSharedPtr<FMovieSceneAnimBusData> UMovieSceneAnimMixerSystem::ReadBusData(FObjectKey BoundObject, FName BusName) const
{
	FMovieSceneAnimBusStorageKey Key;
	Key.BoundObjectKey = BoundObject;
	Key.BusName = BusName;

	const TSharedPtr<FMovieSceneAnimBusData>* Found = BusStorage.Find(Key);
	return Found ? *Found : nullptr;
}

void UMovieSceneAnimMixerSystem::ClearBusStorage()
{
	BusStorage.Reset();
}

bool UMovieSceneAnimMixerSystem::IsRelevantImpl(UMovieSceneEntitySystemLinker* InLinker) const
{
	return Mixers.Num() != 0;
}

void UMovieSceneAnimMixerSystem::OnLink()
{
	RootMotionSystem = Linker->LinkSystem<UMovieSceneRootMotionSystem>();
	Linker->SystemGraph.AddReference(this, RootMotionSystem);

	// Force-link the pre-animated state cache when we come online so it's in the
	// graph before the Instantiation phase starts. Without this, the cache only
	// links when RestoreState-tagged entities first appear - which can happen
	// mid-phase as section entities are imported - and the cache gets sorted
	// upstream of us after we're already running, tripping the in-flight ensure.
	UMovieSceneCachePreAnimatedStateSystem* CacheSystem = Linker->LinkSystem<UMovieSceneCachePreAnimatedStateSystem>();
	Linker->SystemGraph.AddReference(this, CacheSystem);
}

void UMovieSceneAnimMixerSystem::OnUnlink()
{
	TracksAwaitingRebuild->Reset();
}

namespace UE::MovieScene
{

/** The accumulated offset cache rebuilds an evaluated update leaves to run once it has finished. */
struct FPendingAccumulatedOffsetRebuilds
{
	struct FRebuild
	{
		TWeakObjectPtr<UMovieSceneAnimationMixerTrack> Track;
		AnimMixerBakeEvaluation::FBakeSequenceRef SequenceRef;
	};

	TWeakPtr<TSet<TWeakObjectPtr<UMovieSceneAnimationMixerTrack>>> WeakTracksAwaitingRebuild;
	TArray<FRebuild> Rebuilds;

	/** Hands the tracks back whether the rebuilds ran or the runner dropped the update before it did, so a dropped
	 *  update leaves them to be queued again. */
	~FPendingAccumulatedOffsetRebuilds()
	{
		if (TSharedPtr<TSet<TWeakObjectPtr<UMovieSceneAnimationMixerTrack>>> TracksAwaitingRebuild = WeakTracksAwaitingRebuild.Pin())
		{
			for (const FRebuild& Rebuild : Rebuilds)
			{
				TracksAwaitingRebuild->Remove(Rebuild.Track);
			}
		}
	}
};

} // namespace UE::MovieScene

void UMovieSceneAnimMixerSystem::QueueAccumulatedOffsetCacheRebuilds()
{
	using namespace UE::MovieScene;

	// A bake's own evaluations swap the mixer's target for a bake target, so a rebuild started from one would
	// restore that bake target rather than the real one. The cache is rebuilt after the next evaluation instead.
	if (UMovieSceneMixerBakeTargetSystem* BakeSystem = Linker->FindSystem<UMovieSceneMixerBakeTargetSystem>())
	{
		if (BakeSystem->bBakeActive)
		{
			return;
		}
	}

	using FRebuild = FPendingAccumulatedOffsetRebuilds::FRebuild;
	TMap<FRootInstanceHandle, TArray<FRebuild>> RebuildsByRootInstance;

	const FInstanceRegistry* InstanceRegistry = Linker->GetInstanceRegistry();
	TSharedRef<FMovieSceneEntitySystemRunner> Runner = Linker->GetRunner();

	for (const TPair<FMovieSceneAnimMixerKey, TSharedPtr<FMovieSceneAnimMixer>>& Pair : Mixers)
	{
		UMovieSceneAnimationMixerTrack* Track = Pair.Value ? Pair.Value->OwnerTrack.Get() : nullptr;
		if (!Track || !Track->HasDirtyAccumulatedOffsetCache() || TracksAwaitingRebuild->Contains(Track))
		{
			continue;
		}

		for (const TWeakPtr<FMovieSceneAnimMixerEntry>& WeakEntry : Pair.Value->WeakEntries)
		{
			TSharedPtr<FMovieSceneAnimMixerEntry> Entry = WeakEntry.Pin();
			if (Entry && Entry->InstanceHandle.IsValid() && InstanceRegistry->IsHandleValid(Entry->InstanceHandle))
			{
				// The rebuild keys its cache in this sequence's time space and maps to root space itself when it bakes.
				const FSequenceInstance& Instance = InstanceRegistry->GetInstance(Entry->InstanceHandle);

				// The runner takes an update off its queue before evaluating it, so anything still queued for this root
				// runs after this one. The rebuild waits for the last of them, since it evaluates at the time it is queued.
				if (Runner->HasQueuedUpdates(Instance.GetRootInstanceHandle()))
				{
					break;
				}

				RebuildsByRootInstance.FindOrAdd(Instance.GetRootInstanceHandle()).Add(
					FRebuild{ Track, AnimMixerBakeEvaluation::FBakeSequenceRef{ Instance.GetRootInstanceHandle(), Instance.GetSequenceID() } });
				TracksAwaitingRebuild->Add(Track);
				break;
			}
		}
	}

	// The rebuild runs once its update has finished, where the runner lets it evaluate. Its bake ends by evaluating
	// the time it found the sequence at, which is the time of this update, now with the rebuilt cache. The update
	// only revisits the time just evaluated, so it is silent and covers no range, and nothing that fires on playing
	// through a range fires again.
	for (TPair<FRootInstanceHandle, TArray<FRebuild>>& Pair : RebuildsByRootInstance)
	{
		const FMovieSceneContext& Evaluated = InstanceRegistry->GetContext(Pair.Key);
		FMovieSceneContext Context(FMovieSceneEvaluationRange(Evaluated.GetTime(), Evaluated.GetFrameRate()), Evaluated.GetStatus());
		Context.SetIsSilent(true);

		TSharedRef<FPendingAccumulatedOffsetRebuilds> Pending = MakeShared<FPendingAccumulatedOffsetRebuilds>();
		Pending->WeakTracksAwaitingRebuild = TracksAwaitingRebuild;
		Pending->Rebuilds = MoveTemp(Pair.Value);

		Runner->QueueUpdate(Context, Pair.Key, FSimpleDelegate::CreateWeakLambda(this, [this, Pending]()
		{
			for (const FRebuild& Rebuild : Pending->Rebuilds)
			{
				TracksAwaitingRebuild->Remove(Rebuild.Track);
				if (UMovieSceneAnimationMixerTrack* Track = Rebuild.Track.Get())
				{
					Track->RebuildDirtyAccumulatedOffsetCache(Linker, Rebuild.SequenceRef);
				}
			}
		}));
	}
}

void UMovieSceneAnimMixerSystem::OnRun(FSystemTaskPrerequisites& InPrerequisites, FSystemSubsequentTasks& Subsequents)
{
	using namespace UE::MovieScene;

	TSharedRef<FMovieSceneEntitySystemRunner> Runner = Linker->GetRunner();

	if (Runner->GetCurrentPhase() == ESystemPhase::Finalization)
	{
		QueueAccumulatedOffsetCacheRebuilds();
		return;
	}

	if (Runner->GetCurrentPhase() == ESystemPhase::Instantiation)
	{
		FBuiltInComponentTypes* BuiltInComponents = FBuiltInComponentTypes::Get();
		FMovieSceneTracksComponentTypes* TrackComponents = FMovieSceneTracksComponentTypes::Get();
		FAnimMixerComponentTypes* AnimMixerComponents = FAnimMixerComponentTypes::Get();

		// ----------------------------------------------------------------------------------------------------------------------------------------
		// Step 1 - Remove expired mixer entries.
		FEntityTaskBuilder()
		.Read(BuiltInComponents->BoundObjectKey)
		.Write(AnimMixerComponents->MixerEntry)
		.FilterAll({ BuiltInComponents->Tags.NeedsUnlink, AnimMixerComponents->Task })
		.Iterate_PerEntity(&Linker->EntityManager,
			[this](FObjectKey BoundObjectKey, TSharedPtr<FMovieSceneAnimMixerEntry>& MixerEntry)
			{
				if (MixerEntry)
				{
					if (TSharedPtr<FMovieSceneAnimMixer> Mixer = MixerEntry->WeakMixer.Pin())
					{
						Mixer->bNeedsResort = true;
					}
				}
				MixerEntry = nullptr;
			}
		);

		// ----------------------------------------------------------------------------------------------------------------------------------------
		// Step 2 - Create new mixer entries for new anim tasks, gathering any new mixer entities that need to be created
		TArray<FMovieSceneAnimMixerKey> NewMixers;

		FEntityTaskBuilder()
		.ReadEntityIDs()
		.Read(BuiltInComponents->InstanceHandle)
		.Read(BuiltInComponents->BoundObjectKey)
		.Write(AnimMixerComponents->Target)
		.Write(AnimMixerComponents->MixerEntry)
		.Read(AnimMixerComponents->Task)
		.Read(AnimMixerComponents->Priority)
		.ReadOptional(TrackComponents->SkeletalAnimation)
		.ReadOptional(AnimMixerComponents->RootMotionSettings)
		.ReadOptional(AnimMixerComponents->MirrorTable)
		.ReadOptional(AnimMixerComponents->EntityOwner)
		.ReadOptional(AnimMixerComponents->MixerLayer)
		.FilterAll({ BuiltInComponents->Tags.NeedsLink})
		.Iterate_PerEntity( &Linker->EntityManager,
		[this, &NewMixers, BuiltInComponents, AnimMixerComponents]
		(
			FMovieSceneEntityID EntityID,
			FInstanceHandle InstanceHandle,
			FObjectKey BoundObjectKey,
			TInstancedStruct<FMovieSceneMixedAnimationTarget>& Target,
			TSharedPtr<FMovieSceneAnimMixerEntry>& InOutMixerEntry,
			TSharedPtr<FAnimNextEvaluationTask> Task,
			int32 Priority,
			const FMovieSceneSkeletalAnimationComponentData* SkelAnimData,
			const FMovieSceneRootMotionSettings* RootMotionSettings,
			const TObjectPtr<UMirrorDataTable>* OptMirrorDataTable,
			const FObjectKey* EntityOwner,
			const TObjectPtr<UMovieSceneAnimationMixerLayer>* MixerLayer)
			{
				// For new entities, we 'resolve' the animation target so if 'Automatic' is picked we choose the right one automatically.
				Target = ResolveAnimationTarget(BoundObjectKey, Target, SkelAnimData);
				FMovieSceneAnimMixerKey Key({ BoundObjectKey, Target });
				TSharedPtr<FMovieSceneAnimMixer> Mixer = Mixers.FindRef(Key);
				if (!Mixer)
				{
					Mixer = MakeShared<FMovieSceneAnimMixer>();
					Mixers.Add(Key, Mixer);
					NewMixers.Add(Key);
				}
				else if (Mixer->WeakEntries.Num() == 0)
				{
					NewMixers.Add(Key);
				}

				// Create a new mixer entry if necessary
				if (!InOutMixerEntry)
				{
					InOutMixerEntry = MakeShared<FMovieSceneAnimMixerEntry>();
				}

				FMovieSceneAnimMixerEntry* Entry = InOutMixerEntry.Get();

				Entry->InstanceHandle = InstanceHandle;
				Entry->EntityID = EntityID;
				Entry->EvalTask = Task;
				Entry->Priority = Priority;
				Entry->CombinedWeight = 0;
				Entry->EasingWeight = 0;
				Entry->SectionWeight = 1.0;
				Entry->MixerLayer = (MixerLayer && MixerLayer->Get()) ? *MixerLayer : nullptr;
				Entry->EntityOwner = EntityOwner ? *EntityOwner : FObjectKey();
				if (RootMotionSettings)
				{
					Entry->RootMotionSettings = *RootMotionSettings;

					// If we know we'll need root motion, ensure it is set up correctly with a lifetime reference that keeps it
					//     alive as long as this entry
					TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotion = FindRootMotion(BoundObjectKey);
					if (!RootMotion)
					{
						RootMotion = MakeShared<FMovieSceneMixerRootMotionComponentData>();

						RootMotion->RootDestination = EMovieSceneRootMotionDestination::RootBone;
						RootMotion->OriginalBoundObject = Cast<USceneComponent>(BoundObjectKey.ResolveObjectPtr());
						AssignRootMotion(BoundObjectKey, RootMotion);
					}

					// Overwrite the RootDestination for the root motion if we have a legacy setting.
					//   If any actual RootDestination components exist, they will simply override this on eval
					switch (RootMotionSettings->LegacySwapRootBone)
					{
					case ESwapRootBone::SwapRootBone_None:
						break;
					case ESwapRootBone::SwapRootBone_Component:
						RootMotion->RootDestination = EMovieSceneRootMotionDestination::Component;
						break;
					case ESwapRootBone::SwapRootBone_Actor:
						RootMotion->RootDestination = EMovieSceneRootMotionDestination::Actor;
						break;
					}

					Entry->RootMotionLifetimeReference = RootMotion;
				}
				else
				{
					Entry->RootMotionLifetimeReference = nullptr;
				}
				const FComponentMask& Type = Linker->EntityManager.GetEntityType(EntityID);
				Entry->bAdditive = Type.Contains(BuiltInComponents->Tags.AdditiveAnimation);
				Entry->bSkipPoseWeight = Type.Contains(AnimMixerComponents->Tags.SkipPoseWeight);
				Entry->bPreBakeRootMotion = Type.Contains(AnimMixerComponents->Tags.PreBakeRootMotion);
				Entry->MirrorTable = OptMirrorDataTable ? *OptMirrorDataTable : nullptr;
				Entry->bIsTransition = Type.Contains(AnimMixerComponents->Tags.Transition);

				TSharedPtr<FMovieSceneAnimMixer> ExistingMixer = Entry->WeakMixer.Pin();
				if (ExistingMixer)
				{
					if (ExistingMixer != Mixer)
					{
						ExistingMixer->WeakEntries.Remove(InOutMixerEntry);
						Entry->WeakMixer = nullptr;

						Mixer->WeakEntries.Emplace(InOutMixerEntry);
						Entry->WeakMixer = Mixer;
					}
				}
				else
				{
					Mixer->WeakEntries.Emplace(InOutMixerEntry);
					Entry->WeakMixer = Mixer;
				}

				Mixer->bNeedsResort = true;

				if (!Mixer->OwnerTrack.IsValid())
				{
					if (UMovieSceneSection* Section = Cast<UMovieSceneSection>(Entry->EntityOwner.ResolveObjectPtr()))
					{
						Mixer->OwnerTrack = Section->GetTypedOuter<UMovieSceneAnimationMixerTrack>();
					}
				}
			});

		// ----------------------------------------------------------------------------------------------------------------------------------------
		// Step 3 - Create new mixer entities
		for (const FMovieSceneAnimMixerKey& NewMixerKey : NewMixers)
		{
			TSharedPtr<FMovieSceneAnimMixer> NewMixer = Mixers.FindChecked(NewMixerKey);
			NewMixer->MixerEntityID = FEntityBuilder()
				.Add(AnimMixerComponents->MeshComponent, FObjectComponent::Weak(NewMixerKey.BoundObjectKey.ResolveObjectPtr()))
				.Add(AnimMixerComponents->Target, NewMixerKey.Target)
				.Add(AnimMixerComponents->MixerTask, nullptr)
				.Add(AnimMixerComponents->MixerNodeDesc, nullptr)
				.AddTag(BuiltInComponents->Tags.RestoreState) // TODO: For now we always restore state on the mixer when it gets unlinked.
				.CreateEntity(&Linker->EntityManager);
		}

		auto SortPredicate = [](const TWeakPtr<FMovieSceneAnimMixerEntry>& A, const TWeakPtr<FMovieSceneAnimMixerEntry>& B)
		{
			return *A.Pin() < *B.Pin();
		};

		// ----------------------------------------------------------------------------------------------------------------------------------------
		// Step 4 - Update mixer entities, and remove stale ones. 
		for (auto It = Mixers.CreateIterator(); It; ++It)
		{
			const FMovieSceneAnimMixerKey& MixerKey = It.Key();
			TSharedPtr<FMovieSceneAnimMixer> Mixer = It.Value();

			// A bus-target mixer contributes to the per-object bus evaluation order,
			// so adding, resorting, or removing one must rebuild that order.
			const bool bIsBusTarget = MixerKey.Target.GetPtr<FMovieSceneAnimBusTarget>() != nullptr;

			if (Mixer->bNeedsResort)
			{
				bool bNeedsRootMotion = false;

				// Remove nullptrs
				for (int32 Index = Mixer->WeakEntries.Num()-1; Index >= 0; --Index)
				{
					if (Mixer->WeakEntries[Index].Pin() == nullptr)
					{
						Mixer->WeakEntries.RemoveAtSwap(Index, 1, EAllowShrinking::No);
					}
				}

				Algo::Sort(Mixer->WeakEntries, SortPredicate);
				Mixer->bNeedsResort = false;

				if (bIsBusTarget)
				{
					GetOrCreateBusTopology(MixerKey.BoundObjectKey).bDirty = true;
				}
			}

			if (Mixer->WeakEntries.IsEmpty())
			{
				Mixer->EvaluationProgram = nullptr;

				if (bIsBusTarget)
				{
					GetOrCreateBusTopology(MixerKey.BoundObjectKey).bDirty = true;
				}

				if (Mixer->MixerEntityID)
				{
					Linker->EntityManager.AddComponent(Mixer->MixerEntityID, BuiltInComponents->Tags.NeedsUnlink, EEntityRecursion::Full);
					Mixer->MixerEntityID = FMovieSceneEntityID();
				}

				It.RemoveCurrent();
			}
		}

		for (auto It = RootMotionByObject.CreateIterator(); It; ++It)
		{
			if (It.Value().Pin() == nullptr)
			{
				It.RemoveCurrent();
			}
		}
		for (auto It = ActorToRootMotion.CreateIterator(); It; ++It)
		{
			if (It.Value().Pin() == nullptr)
			{
				It.RemoveCurrent();
			}
		}

		// ----------------------------------------------------------------------------------------------------------------------------------------
		// Step 5. Mutate transforms as necessary to include their root motion

		// A transform is handed to the root motion data only while a mixer for the same object is left to write it
		// back. Where none is, as in a gap that resets to the origin, the transform applies directly.
		TSet<FObjectKey> ObjectsWithMixers;
		for (const TPair<FMovieSceneAnimMixerKey, TSharedPtr<FMovieSceneAnimMixer>>& Pair : Mixers)
		{
			// Bus mixers feed another mixer rather than writing the root themselves.
			if (!Pair.Key.Target.GetPtr<FMovieSceneAnimBusTarget>())
			{
				ObjectsWithMixers.Add(Pair.Key.BoundObjectKey);
			}
		}

		struct FMutateTransforms : IMovieSceneConditionalEntityMutation
		{
			const TMap<FObjectKey, TWeakPtr<FMovieSceneMixerRootMotionComponentData>>* RootMotionByObject;
			const TMultiMap<FObjectKey, TWeakPtr<FMovieSceneMixerRootMotionComponentData>>* ActorToRootMotion;
			const TSet<FObjectKey>* ObjectsWithMixers;

			FComponentTypeID AnimMixerPoseProducer;

			FMutateTransforms(
				const TMap<FObjectKey, TWeakPtr<FMovieSceneMixerRootMotionComponentData>>* InRootMotionByObject,
				const TMultiMap<FObjectKey, TWeakPtr<FMovieSceneMixerRootMotionComponentData>>* InActorToRootMotion,
				const TSet<FObjectKey>* InObjectsWithMixers)
				: RootMotionByObject(InRootMotionByObject)
				, ActorToRootMotion(InActorToRootMotion)
				, ObjectsWithMixers(InObjectsWithMixers)
				, AnimMixerPoseProducer(FMovieSceneTracksComponentTypes::Get()->Tags.AnimMixerPoseProducer)
			{
			}

			/** Whether root motion data for this object will be written back by a mixer this frame. */
			bool IsWrittenByMixer(const TWeakPtr<FMovieSceneMixerRootMotionComponentData>& WeakRootMotion) const
			{
				TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotion = WeakRootMotion.Pin();
				return RootMotion && ObjectsWithMixers->Contains(FObjectKey(RootMotion->OriginalBoundObject.Get()));
			}

			virtual void CreateMutation(FEntityManager* EntityManager, FComponentMask* InOutEntityComponentTypes) const override
			{
				if (InOutEntityComponentTypes->Contains(AnimMixerPoseProducer))
				{
					InOutEntityComponentTypes->Remove(AnimMixerPoseProducer);
				}
				else
				{
					InOutEntityComponentTypes->Set(AnimMixerPoseProducer);
				}
			}
			virtual void MarkAllocation(FEntityAllocation* Allocation, TBitArray<>& OutEntitiesToMutate) const
			{
				TComponentReader<UObject*> BoundObjects = Allocation->ReadComponents(FBuiltInComponentTypes::Get()->BoundObject);
				const bool bAlreadyRedirectingToRoot = Allocation->HasComponent(AnimMixerPoseProducer);

				const int32 NumEntities = Allocation->Num();
				for (int32 Index = 0; Index < NumEntities; ++Index)
				{
					USceneComponent* SceneComponent = Cast<USceneComponent>(BoundObjects[Index]);

					if (!SceneComponent)
					{
						continue;
					}

					bool bNeedsTracking = false;
					if (const TWeakPtr<FMovieSceneMixerRootMotionComponentData>* RootMotion = RootMotionByObject->Find(SceneComponent))
					{
						bNeedsTracking = IsWrittenByMixer(*RootMotion);
					}
					if (!bNeedsTracking)
					{
						AActor* Owner = SceneComponent->GetOwner();
						if (Owner && Owner->GetRootComponent() == SceneComponent)
						{
							const FObjectKey OwnerKey(Owner);
							for (auto It = ActorToRootMotion->CreateConstKeyIterator(OwnerKey); It && !bNeedsTracking; ++It)
							{
								bNeedsTracking = IsWrittenByMixer(It.Value());
							}
						}
					}

					if (bAlreadyRedirectingToRoot != bNeedsTracking)
					{
						OutEntitiesToMutate.PadToNum(Index+1, false);
						OutEntitiesToMutate[Index] = true;
					}
				}
			}
		};

		FMutateTransforms Mutation(&RootMotionByObject, &ActorToRootMotion, &ObjectsWithMixers);
		FEntityComponentFilter Filter;
		Filter.All({ BuiltInComponents->BoundObject, TrackComponents->ComponentTransform.PropertyTag, BuiltInComponents->CustomPropertyIndex });
		Linker->EntityManager.MutateConditional(Filter, Mutation);
	}
}

void UMovieSceneAnimMixerSystem::OnSchedulePersistentTasks(UE::MovieScene::IEntitySystemScheduler* TaskScheduler)
{
	using namespace UE::MovieScene;

	FBuiltInComponentTypes* BuiltInComponents = FBuiltInComponentTypes::Get();
	FMovieSceneTracksComponentTypes* TrackComponents = FMovieSceneTracksComponentTypes::Get();
	FAnimMixerComponentTypes* AnimMixerComponents = FAnimMixerComponentTypes::Get();

	// TODO: We should be able to optimize here if we figure out which tasks won't contribute to the final pose. This should be doable 
	// with a little extra API and pre-examination of per-bone blend weights, etc.

	// Update mixer entry tasks- todo this is slow with the current data hierarchy
	// Maybe we want a flat map of entity id to entry, and then put indices into that into the mixer or something similar.
	FTaskID UpdateTask = FEntityTaskBuilder()
		.Read(AnimMixerComponents->Task)
		.Write(AnimMixerComponents->MixerEntry)
		.ReadOptional(AnimMixerComponents->NodeDesc)
		.ReadOptional(AnimMixerComponents->RootMotionSettings)
		.ReadOptional(BuiltInComponents->WeightAndEasingResult)
		.ReadOptional(BuiltInComponents->EasingResult)
		.ReadOptional(BuiltInComponents->WeightResult)
		.ReadOptional(AnimMixerComponents->BoneMatchTransform)
		.ReadOptional(BuiltInComponents->EvalTime)
		.FilterNone({BuiltInComponents->Tags.NeedsUnlink, BuiltInComponents->Tags.Ignored})
		.Schedule_PerEntity<FUpdateTaskEntities>(&Linker->EntityManager, TaskScheduler);

	// For each mixer, build the evaluation program task list.
	// Run on the game thread while the anim node path is active. That path rewrites published
	// descriptions in place, and draining a running anim evaluation first is a game thread call.
	FTaskParams MixParams(TEXT("Evaluate Anim Mixers"));
	if (ShouldUseAnimOpMixer())
	{
		MixParams.ForceGameThread();
	}

	FTaskID MixTask = FEntityTaskBuilder()
		.Read(AnimMixerComponents->MeshComponent)
		.Read(AnimMixerComponents->Target)
		.Write(AnimMixerComponents->MixerTask)
		.Write(AnimMixerComponents->MixerNodeDesc)
		.FilterNone({BuiltInComponents->Tags.Ignored})
		.SetParams(MixParams)
		.Schedule_PerEntity<FEvaluateAnimMixers>(&Linker->EntityManager, TaskScheduler, &Mixers, &RootMotionByObject, Linker, this);

	TaskScheduler->AddPrerequisite(UpdateTask, MixTask);
}

void UMovieSceneAnimMixerSystem::OnCleanTaggedGarbage()
{
	using namespace UE::MovieScene;

	FBuiltInComponentTypes* BuiltInComponents = FBuiltInComponentTypes::Get();
	FAnimMixerComponentTypes* AnimMixerComponents = FAnimMixerComponentTypes::Get();

	FEntityTaskBuilder()
	.Read(BuiltInComponents->BoundObjectKey)
	.Write(AnimMixerComponents->MixerEntry)
	.FilterAll({ BuiltInComponents->Tags.NeedsUnlink, AnimMixerComponents->Task })
	.Iterate_PerEntity(&Linker->EntityManager,
		[this](FObjectKey BoundObjectKey, TSharedPtr<FMovieSceneAnimMixerEntry>& MixerEntry)
		{
			if (MixerEntry)
			{
				TSharedPtr<FMovieSceneAnimMixer> Mixer = MixerEntry->WeakMixer.Pin();
				if (Mixer)
				{
					Mixer->bNeedsResort = true;
				}
			}
			MixerEntry = nullptr;
		}
	);

	FEntityTaskBuilder()
	.Read(AnimMixerComponents->MeshComponent)
	.Read(AnimMixerComponents->Target)
	.FilterAll({ BuiltInComponents->Tags.NeedsUnlink, AnimMixerComponents->MixerTask })
	.Iterate_PerEntity(&Linker->EntityManager,
		[this](FObjectComponent MeshComponent, const TInstancedStruct<FMovieSceneMixedAnimationTarget>& Target)
		{
			RootMotionByObject.Remove(MeshComponent.GetObject());
			Mixers.Remove(FMovieSceneAnimMixerKey({ MeshComponent.GetObject(), Target }));
		}
	);
}

TInstancedStruct<FMovieSceneMixedAnimationTarget> UMovieSceneAnimMixerSystem::ResolveAnimationTarget(FObjectKey ObjectKey, const TInstancedStruct<FMovieSceneMixedAnimationTarget>& InTarget, const FMovieSceneSkeletalAnimationComponentData* SkelAnimData)
{
	// If user has selected the default 'automatic' target, attempt to choose one automatically for them.
	if (!InTarget.IsValid() || InTarget.GetScriptStruct() == FMovieSceneMixedAnimationTarget::StaticStruct())
	{
		if (UObject* Object = ObjectKey.ResolveObjectPtr())
		{
			USkeletalMeshComponent* SkeletalMeshComponent = Cast<USkeletalMeshComponent>(Object);
			UUAFComponent* AnimNextComponent = nullptr;
			if (!SkeletalMeshComponent)
			{
				if (AActor* Actor = Cast<AActor>(Object))
				{
					SkeletalMeshComponent = Actor->FindComponentByClass<USkeletalMeshComponent>();
					AnimNextComponent = SkeletalMeshComponent->GetOwner()->FindComponentByClass<UUAFComponent>();
				}
			}
			else 
			{
				AnimNextComponent = SkeletalMeshComponent->GetOwner()->FindComponentByClass<UUAFComponent>();
			}

			if (AnimNextComponent != nullptr && (!SkeletalMeshComponent || !SkeletalMeshComponent->bEnableAnimation))
			{
				// If we have an anim next component and the skeletal mesh component has animation disabled, default to anim next target
				return TInstancedStruct<FMovieSceneAnimNextInjectionTarget>::Make();
			}
			else if (SkeletalMeshComponent)
			{
				// Backwards compatibility- are they forcing custom mode?
				const bool bForceCustomMode = SkelAnimData != nullptr && SkelAnimData->Section && SkelAnimData->Section->Params.bForceCustomMode;

				if (!bForceCustomMode)
				{
					if (UAnimInstance* AnimInstance = SkeletalMeshComponent->GetAnimInstance())
					{
						if (const FAnimSubsystem_SequencerMixer* MixerSubsystem = AnimInstance->FindSubsystem<FAnimSubsystem_SequencerMixer>())
						{
							FName BlueprintNodeName = FAnimNode_SequencerMixerTarget::DefaultTargetName;
						
							// Backwards compatibility- if we have skel anim data with a 'SlotName', use that as the name.
							if (SkelAnimData != nullptr && SkelAnimData->Section && !SkelAnimData->Section->Params.SlotName.IsNone())
							{
								BlueprintNodeName = SkelAnimData->Section->Params.SlotName;
							}
						
							// We have an anim blueprint with sequencer mixer target node(s). Create a target using the default target name.
							return TInstancedStruct<FMovieSceneAnimBlueprintTarget>::Make((FMovieSceneAnimBlueprintTarget(BlueprintNodeName)));
						}
					}
				}

				// Fallback to using a custom anim instance as the target
				return TInstancedStruct<FMovieSceneAnimInstanceTarget>::Make();
			}
		}
	}
	return InTarget;
}

namespace UE::MovieScene
{

void BindMixerValues(FMovieSceneAnimMixer& Mixer, TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& Tree)
{
	DescReconcile::BindMixerTreeValues(Tree, [&Mixer](const FMovieSceneAnimMixerContainerSlot* Slot) -> TSharedPtr<FAnimMixerValueStore>*
		{
			if (Slot == nullptr)
			{
				return &Mixer.ValueStore;
			}

			for (const TWeakPtr<FMovieSceneAnimMixerEntry>& WeakEntry : Mixer.WeakEntries)
			{
				const TSharedPtr<FMovieSceneAnimMixerEntry> Entry = WeakEntry.Pin();
				if (Entry && Entry->EntityOwner == Slot->Section && Entry->InstanceHandle == Slot->Instance)
				{
					// The entry is owned by its entity, which outlives this call
					return &Entry->ValueStore;
				}
			}

			return nullptr;
		});
}

}

#if WITH_DEV_AUTOMATION_TESTS
namespace UE::MovieScene
{

bool BuildMixerOutputsForTest(
	const FMovieSceneAnimMixer& Mixer,
	TSharedPtr<UE::UAF::FEvaluationProgram>& OutProgram,
	FAnimMixerNodeDescPtr& OutNodeTree,
	const TMap<TWeakObjectPtr<UMovieSceneAnimationMixerLayer>, FLayerBlendTaskBuilder>* LayerBlendTaskMap)
{
	FProgramBuildContext BuildContext;
	BuildContext.LayerBlendTaskMap = LayerBlendTaskMap;

	FProgramBuildFilter BuildFilter;

	FTaskProgramEmitter TaskEmitter;
	const bool bTaskEmitted = BuildProgramFromEntries(TaskEmitter, Mixer, BuildContext, BuildFilter, nullptr);
	OutProgram = bTaskEmitted ? TaskEmitter.Program : nullptr;

	FDescTreeEmitter DescEmitter;
	if (!BuildFilter.bPushImplicitReferenceBase)
	{
		DescEmitter.SeedBasePose();
	}
	const bool bDescEmitted = BuildProgramFromEntries(DescEmitter, Mixer, BuildContext, BuildFilter, nullptr);
	OutNodeTree = bDescEmitted ? DescEmitter.GetRoot() : nullptr;

	return bTaskEmitted && bDescEmitted;
}

}
#endif
