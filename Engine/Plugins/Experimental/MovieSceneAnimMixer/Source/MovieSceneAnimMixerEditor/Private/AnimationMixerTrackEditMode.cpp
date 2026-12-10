// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimationMixerTrackEditMode.h"

#include "AnimMixerBakeEvaluation.h"
#include "AnimMixerFocusedInstance.h"
#include "AnimMixerBakeHelper.h"
#include "AnimMixerRootTransformMode.h"
#include "AnimMixerTrailHierarchy.h"
#include "AnimMixerBoneMatching.h"
#include "Algo/StableSort.h"
#include "UAFDataRegistry.h"
#include "ReferencePose.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Components/SkeletalMeshComponent.h"
#include "EditorModeManager.h"
#include "ILevelEditor.h"
#include "InteractiveToolManager.h"
#include "LevelEditor.h"
#include "TrailHierarchy.h"
#include "Tools/EdModeInteractiveToolsContext.h"
#include "SequencerToolsEditMode.h"
#include "EditorViewportClient.h"
#include "Engine/SkeletalMesh.h"
#include "Evaluation/MovieSceneEvaluationTemplateInstance.h"
#include "Framework/Application/SlateApplication.h"
#include "MovieScene.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneRootMotionSection.h"
#include "MovieSceneRootMotionTargetDecoration.h"
#include "MovieSceneSequence.h"
#include "MovieSceneToolHelpers.h"
#include "SkeletalDebugRendering.h"
#include "Tools/TrailCategory.h"
#include "Tools/MotionTrailOptions.h"
#include "Systems/MovieSceneRootMotionSystem.h"
#include "Systems/MovieSceneAnimMixerSystem.h"
#include "EntitySystem/MovieSceneEntitySystemLinker.h"
#include "Tools/MotionTrailMenuHelpers.h"
#include "UnrealEdGlobals.h"

IMPLEMENT_HIT_PROXY(HMixerEditModeRootHitProxy, HHitProxy);

#define LOCTEXT_NAMESPACE "AnimationMixerTrackEditMode"

namespace UE::Sequencer
{

void FOffsetDragState::SnapshotFromDecoration(UMovieSceneRootMotionSettingsDecoration* Decoration, FFrameTime Time)
{
	Reset();
	if (!Decoration)
	{
		return;
	}
	double Val = 0.0;
	if (Decoration->Location[0].Evaluate(Time, Val)) { DragStartLocationOffset.X = Val; }
	if (Decoration->Location[1].Evaluate(Time, Val)) { DragStartLocationOffset.Y = Val; }
	if (Decoration->Location[2].Evaluate(Time, Val)) { DragStartLocationOffset.Z = Val; }
	if (Decoration->Rotation[0].Evaluate(Time, Val)) { DragStartRotationOffset.Roll = Val; }
	if (Decoration->Rotation[1].Evaluate(Time, Val)) { DragStartRotationOffset.Pitch = Val; }
	if (Decoration->Rotation[2].Evaluate(Time, Val)) { DragStartRotationOffset.Yaw = Val; }
}

namespace
{
	// Pseudo-inverse of the symmetric positive semi-definite 3x3 block of Matrix, from its eigen-decomposition by
	// cyclic Jacobi rotations. Eigenvalues at or below RelativeCutoff times the largest count as zero; bOutFullRank
	// says whether none did.
	FMatrix SymmetricPseudoInverse(const FMatrix& Matrix, double RelativeCutoff, bool& bOutFullRank)
	{
		double A[3][3];
		double V[3][3] = { { 1.0, 0.0, 0.0 }, { 0.0, 1.0, 0.0 }, { 0.0, 0.0, 1.0 } };
		for (int32 Row = 0; Row < 3; ++Row)
		{
			for (int32 Column = 0; Column < 3; ++Column)
			{
				A[Row][Column] = Matrix.M[Row][Column];
			}
		}

		constexpr int32 Pairs[3][2] = { { 0, 1 }, { 0, 2 }, { 1, 2 } };
		for (int32 Sweep = 0; Sweep < 50; ++Sweep)
		{
			const double OffDiagonal = FMath::Abs(A[0][1]) + FMath::Abs(A[0][2]) + FMath::Abs(A[1][2]);
			const double Diagonal = FMath::Abs(A[0][0]) + FMath::Abs(A[1][1]) + FMath::Abs(A[2][2]);
			if (OffDiagonal <= 1.e-15 * Diagonal)
			{
				break;
			}

			for (const int32 (&Pair)[2] : Pairs)
			{
				const int32 P = Pair[0];
				const int32 Q = Pair[1];
				if (A[P][Q] == 0.0)
				{
					continue;
				}

				// Rotate in the (P, Q) plane so A[P][Q] becomes zero: A = R^T * A * R, V = V * R.
				const double Theta = (A[Q][Q] - A[P][P]) / (2.0 * A[P][Q]);
				const double T = (Theta >= 0.0 ? 1.0 : -1.0) / (FMath::Abs(Theta) + FMath::Sqrt(Theta * Theta + 1.0));
				const double C = 1.0 / FMath::Sqrt(T * T + 1.0);
				const double S = T * C;
				for (int32 K = 0; K < 3; ++K)
				{
					const double KP = A[K][P];
					const double KQ = A[K][Q];
					A[K][P] = C * KP - S * KQ;
					A[K][Q] = S * KP + C * KQ;
				}
				for (int32 K = 0; K < 3; ++K)
				{
					const double PK = A[P][K];
					const double QK = A[Q][K];
					A[P][K] = C * PK - S * QK;
					A[Q][K] = S * PK + C * QK;
				}
				for (int32 K = 0; K < 3; ++K)
				{
					const double KP = V[K][P];
					const double KQ = V[K][Q];
					V[K][P] = C * KP - S * KQ;
					V[K][Q] = S * KP + C * KQ;
				}
			}
		}

		const double Largest = FMath::Max3(A[0][0], A[1][1], A[2][2]);
		FMatrix Result(EForceInit::ForceInitToZero);
		Result.M[3][3] = 1.0;
		bOutFullRank = true;
		for (int32 Eigen = 0; Eigen < 3; ++Eigen)
		{
			const double Value = A[Eigen][Eigen];
			if (Value <= RelativeCutoff * Largest || Value <= 0.0)
			{
				bOutFullRank = false;
				continue;
			}
			for (int32 Row = 0; Row < 3; ++Row)
			{
				for (int32 Column = 0; Column < 3; ++Column)
				{
					Result.M[Row][Column] += V[Row][Eigen] * V[Column][Eigen] / Value;
				}
			}
		}
		return Result;
	}
}

FVector FOffsetDragState::SolveOffsetDelta(const FMatrix& OffsetToWorld, const FVector& RootDelta)
{
	const FMatrix& J = OffsetToWorld;
	const FMatrix Transposed = J.GetTransposed();

	// The eigenvalues of J^T J are the squares of how far the offset moves the root along each direction. One at or
	// below this fraction of the largest is a direction moved less than a thousandth as far as the strongest.
	constexpr double RelativeCutoff = 1.e-6;
	bool bFullRank = false;
	const FMatrix PseudoInverse = SymmetricPseudoInverse(Transposed * J, RelativeCutoff, bFullRank);

	// Every direction reachable: the one offset change that moves the root by RootDelta.
	if (bFullRank)
	{
		return J.Inverse().TransformVector(RootDelta);
	}

	// Otherwise no offset moves the root by RootDelta (an axis the edit cannot move, or two axes that move the root
	// the same, or nearly the same, way). Take the smallest offset change that comes closest,
	// Delta = RootDelta * (J^T J)^+ * J^T.
	return Transposed.TransformVector(PseudoInverse.TransformVector(RootDelta));
}

void FOffsetDragState::AccumulateWorldDelta(const FVector& WorldDrag, const FRotator& WorldRot, const FOffsetDragMapping& Mapping)
{
	const FVector Target = WorldDrag - Mapping.KeyInsertionShift;
	if (!Target.IsZero())
	{
		AccumulatedLocalDrag += SolveOffsetDelta(Mapping.OffsetToWorld, Target);
	}
	AccumulatedLocalRot += WorldRot;
}

FOffsetDragMapping FOffsetDragState::ComputeOffsetToWorld(
	UMovieSceneSection* Section,
	UMovieSceneRootMotionSettingsDecoration* Decoration,
	FFrameNumber KeyTime,
	const FVector& LocationOffset,
	bool bShouldAutoKey,
	const FOffsetDragFrame& Frame,
	bool bRetangent,
	uint8 EditedAxes)
{
	auto Linear = [](const FTransform& Transform)
	{
		return Transform.ToMatrixWithScale().RemoveTranslation();
	};

	FOffsetDragMapping Mapping;
	Mapping.OffsetToWorld = Frame.AnimRootToWorld;
	if (!Section || !Decoration)
	{
		return Mapping;
	}

	// How a change in the offset's translation at a time reaches the anchored root, for each time it reaches it.
	struct FTerm
	{
		FFrameTime Time;
		FMatrix OffsetToAnimRoot;
	};
	TArray<FTerm, TInlineAllocator<4>> Terms;
	Terms.Add({ FFrameTime(KeyTime), Linear(Frame.AnimSpaceAccumulatedTransform) });

	// The loop anchors the runtime multiplied the root by, when the section accumulates (see the mixer system).
	UMovieSceneAnimationMixerTrack* MixerTrack = Section->GetTypedOuter<UMovieSceneAnimationMixerTrack>();
	const UMovieSceneRootMotionTargetDecoration* Target = MixerTrack ? MixerTrack->FindDecoration<UMovieSceneRootMotionTargetDecoration>() : nullptr;
	const UMovieSceneRootMotionSection* RootMotionSection = Target ? Target->GetRootMotionSection() : nullptr;
	const UMovieScene* MovieScene = Section->GetTypedOuter<UMovieScene>();
	const EMovieSceneRootMotionTransformMode Mode = Decoration->GetRootTransformMode();
	const bool bCrossSection = Mode == EMovieSceneRootMotionTransformMode::AccumulatedOffset;
	const bool bLoops = Decoration->GetLoopMode() == EMovieSceneAnimLoopMode::Accumulated && Mode != EMovieSceneRootMotionTransformMode::Override;
	if (RootMotionSection && MovieScene && Section->HasStartFrame() && (bCrossSection || bLoops)
		&& RootMotionSection->HasApplicableAccumulatedEntry(FFrameTime(Section->GetInclusiveStartFrame()), Section, bCrossSection))
	{
		for (const FFrameNumber LoopStart : UMovieSceneRootMotionSection::GetLoopTransitionTicks(Section))
		{
			if (LoopStart > KeyTime)
			{
				break;
			}

			const FFrameTime OffsetTime = FFrameTime(LoopStart) - 1;
			FTransform Previous = RootMotionSection->GetAnimSpaceAccumulatedOffsetForSection(OffsetTime, Section, bCrossSection);
			if (Previous.Equals(FTransform::Identity))
			{
				// As in the cache: with no anchor before the loop, it was built from the initial root.
				Previous = Decoration->GetInitialRootTransformAtTime(OffsetTime, MovieScene->GetTickResolution());
			}
			const FTransform Next = RootMotionSection->GetAnimSpaceAccumulatedOffsetForSection(FFrameTime(LoopStart), Section, bCrossSection);

			FMatrix Term = Linear(Previous);
			const FMatrix NextLinear = Linear(Next);
			for (int32 Row = 0; Row < 3; ++Row)
			{
				for (int32 Column = 0; Column < 3; ++Column)
				{
					Term.M[Row][Column] -= NextLinear.M[Row][Column];
				}
			}
			Terms.Add({ OffsetTime, Term });
		}
	}

	auto ValueAt = [](const FMovieSceneDoubleChannel& Channel, FFrameTime Time)
	{
		double Value = 0.0;
		Channel.Evaluate(Time, Value);
		return Value;
	};

	// Per term, how much the edit changes each axis's curve per unit of offset, and how much adding the key changes
	// it before the value moves. The channel is copied as the edit leaves it at the current offset (which adds the
	// key if the edit would), then edited once more. Without re-tangenting the edit then only moves the key's value,
	// so the curve is linear in it and a unit change gives the weight exactly. Re-tangented curves flatten around
	// extremes, so the weight there is the central difference of a small change.
	TArray<FVector, TInlineAllocator<4>> Weights;
	TArray<FVector, TInlineAllocator<4>> InsertionChanges;
	Weights.SetNumZeroed(Terms.Num());
	InsertionChanges.SetNumZeroed(Terms.Num());
	const double Step = bRetangent ? 0.01 : 1.0;
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		// An axis the edit leaves alone neither moves the root nor shifts it.
		if (!(EditedAxes & (1 << Axis)))
		{
			continue;
		}

		const double Value = LocationOffset[Axis];
		FMovieSceneDoubleChannel Keyed = Decoration->Location[Axis];
		UAnimationMixerTrackEditMode::SetOffsetKey(Keyed, KeyTime, Value, bShouldAutoKey, bRetangent);

		TArray<double, TInlineAllocator<4>> Base;
		for (int32 Index = 0; Index < Terms.Num(); ++Index)
		{
			Base.Add(ValueAt(Keyed, Terms[Index].Time));
			InsertionChanges[Index][Axis] = Base[Index] - ValueAt(Decoration->Location[Axis], Terms[Index].Time);
		}

		TArray<double, TInlineAllocator<4>> Above;
		UAnimationMixerTrackEditMode::SetOffsetKey(Keyed, KeyTime, Value + Step, bShouldAutoKey, bRetangent);
		for (int32 Index = 0; Index < Terms.Num(); ++Index)
		{
			Above.Add(ValueAt(Keyed, Terms[Index].Time));
		}

		if (bRetangent)
		{
			UAnimationMixerTrackEditMode::SetOffsetKey(Keyed, KeyTime, Value - Step, bShouldAutoKey, bRetangent);
		}
		for (int32 Index = 0; Index < Terms.Num(); ++Index)
		{
			Weights[Index][Axis] = bRetangent
				? (Above[Index] - ValueAt(Keyed, Terms[Index].Time)) / (2.0 * Step)
				: (Above[Index] - Base[Index]) / Step;
		}
	}

	FMatrix OffsetToAnimRoot(EForceInit::ForceInitToZero);
	FVector InsertionShiftAnimRoot = FVector::ZeroVector;
	for (int32 Index = 0; Index < Terms.Num(); ++Index)
	{
		// Row Axis of the term carries a change in that axis of the offset.
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			for (int32 Column = 0; Column < 3; ++Column)
			{
				OffsetToAnimRoot.M[Axis][Column] += Weights[Index][Axis] * Terms[Index].OffsetToAnimRoot.M[Axis][Column];
			}
		}
		InsertionShiftAnimRoot += Terms[Index].OffsetToAnimRoot.TransformVector(InsertionChanges[Index]);
	}
	OffsetToAnimRoot.M[3][3] = 1.0;

	Mapping.OffsetToWorld = OffsetToAnimRoot * Frame.AnimRootToWorld;
	Mapping.KeyInsertionShift = Frame.AnimRootToWorld.TransformVector(InsertionShiftAnimRoot);
	return Mapping;
}

FVector FOffsetDragState::SolveKeyedOffsetDelta(
	UMovieSceneSection* Section,
	UMovieSceneRootMotionSettingsDecoration* Decoration,
	FFrameNumber KeyTime,
	const FVector& LocationOffset,
	bool bShouldAutoKey,
	const FOffsetDragFrame& Frame,
	bool bRetangent,
	const FVector& RootDelta,
	uint8& OutEditedAxes)
{
	constexpr uint8 AllAxes = 0b111;
	FOffsetDragMapping Mapping = ComputeOffsetToWorld(Section, Decoration, KeyTime, LocationOffset, bShouldAutoKey, Frame, bRetangent, AllAxes);

	// Which axes the drag moves, from the drag alone: an axis added only to cancel the shift its own new key causes
	// is not one the drag changes.
	FVector Delta = SolveOffsetDelta(Mapping.OffsetToWorld, RootDelta);

	constexpr double Unchanged = 1.e-6;
	uint8 ChangedAxes = 0;
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		if (FMath::Abs(Delta[Axis]) > Unchanged)
		{
			ChangedAxes |= 1 << Axis;
		}
	}

	if (ChangedAxes != AllAxes)
	{
		Mapping = ComputeOffsetToWorld(Section, Decoration, KeyTime, LocationOffset, bShouldAutoKey, Frame, bRetangent, ChangedAxes);
	}
	Delta = SolveOffsetDelta(Mapping.OffsetToWorld, RootDelta - Mapping.KeyInsertionShift);
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		if (!(ChangedAxes & (1 << Axis)))
		{
			Delta[Axis] = 0.0;
		}
	}

	OutEditedAxes = ChangedAxes;
	return Delta;
}

} // namespace UE::Sequencer

using namespace UE::Sequencer;

namespace
{
	const FName MixerToolbarOwnerName = "AnimMixerViewportToolbar";
}

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimationMixerTrackEditMode)

FEditorModeID UAnimationMixerTrackEditMode::ModeName("EditMode.AnimationMixerTrackEditMode");

UAnimationMixerTrackEditMode::UAnimationMixerTrackEditMode()
{
	Info = FEditorModeInfo(
		ModeName,
		LOCTEXT("ModeName", "Animation Mixer"),
		FSlateIcon(),
		false
	);
}

void UAnimationMixerTrackEditMode::Enter()
{
	UBaseLegacyWidgetEdMode::Enter();

	UE::Sequencer::MotionTrailMenu::RegisterMotionPathsToolbarEntry(
		"LevelEditor.ViewportToolbar.Transform",
		MixerToolbarOwnerName,
		"MixerTrails",
		LOCTEXT("MixerTrailsLabel", "Mixer Trails"),
		LOCTEXT("MixerTrailsTooltip", "Toggle animation mixer root motion trails"),
		ETrailCategory::AnimMixer);

	// Activate the SequencerToolsEditMode so the motion trail tool infrastructure
	// is available. This is the same mode ControlRig activates — it registers the
	// "SequencerMotionTrail" tool type with the interactive tools context and is
	// compatible with all other modes.
	Owner->ActivateMode(USequencerToolsEditMode::ModeName);

	// Subscribe after activating SequencerToolsEditMode so its broadcast doesn't
	// re-enter our handler.
	EditorModeIDChangedHandle = Owner->OnEditorModeIDChanged().AddUObject(
		this, &UAnimationMixerTrackEditMode::OnEditorModeIDChanged);
}

void UAnimationMixerTrackEditMode::SetSequencer(const TSharedPtr<ISequencer>& InSequencer)
{
	// Unsubscribe from previous sequencer if any
	if (TSharedPtr<ISequencer> OldSequencer = WeakSequencer.Pin())
	{
		OldSequencer->GetSelectionChangedSections().Remove(SectionSelectionChangedHandle);
		OldSequencer->OnMovieSceneDataChanged().Remove(MovieSceneDataChangedHandle);
		SectionSelectionChangedHandle.Reset();
		MovieSceneDataChangedHandle.Reset();
	}

	WeakSequencer = InSequencer;

	if (InSequencer)
	{
		SectionSelectionChangedHandle = InSequencer->GetSelectionChangedSections().AddUObject(
			this, &UAnimationMixerTrackEditMode::OnSequencerSectionSelectionChanged);
		MovieSceneDataChangedHandle = InSequencer->OnMovieSceneDataChanged().AddUObject(
			this, &UAnimationMixerTrackEditMode::OnMovieSceneDataChanged);
	}
}

void UAnimationMixerTrackEditMode::Exit()
{
	if (TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin())
	{
		Sequencer->GetSelectionChangedSections().Remove(SectionSelectionChangedHandle);
		Sequencer->OnMovieSceneDataChanged().Remove(MovieSceneDataChangedHandle);
		SectionSelectionChangedHandle.Reset();
		MovieSceneDataChangedHandle.Reset();
	}

	Owner->OnEditorModeIDChanged().Remove(EditorModeIDChangedHandle);
	EditorModeIDChangedHandle.Reset();

	if (bIsTransacting)
	{
		if (GEditor)
		{
			GEditor->EndTransaction();
		}
		bIsTransacting = false;
	}

	UE::Sequencer::MotionTrailMenu::UnregisterMotionPathsToolbarEntry(MixerToolbarOwnerName);

	UBaseLegacyWidgetEdMode::Exit();
}

void UAnimationMixerTrackEditMode::Tick(FEditorViewportClient* ViewportClient, float DeltaTime)
{
	UBaseLegacyWidgetEdMode::Tick(ViewportClient, DeltaTime);

	// Tick the tool manager so the motion trail tool updates even when no
	// other edit mode (e.g. ControlRig) drives the tool manager.
	FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>(TEXT("LevelEditor"));
	if (LevelEditorModule)
	{
		TSharedPtr<ILevelEditor> LevelEditor = LevelEditorModule->GetLevelEditorInstance().Pin();
		if (LevelEditor.IsValid())
		{
			UInteractiveToolManager* ToolManager = LevelEditor->GetEditorModeManager().GetInteractiveToolsContext()->ToolManager;
			if (ToolManager->GetActiveTool(EToolSide::Left))
			{
				ToolManager->Tick(DeltaTime);
			}
		}
	}
}

void UAnimationMixerTrackEditMode::Render(const FSceneView* View, FViewport* Viewport, FPrimitiveDrawInterface* PDI)
{
	TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		return;
	}

	const UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!MovieScene)
	{
		return;
	}

	const FLinearColor Colors[5] = {
		FLinearColor(1.0f, 0.0f, 1.0f, 1.0f),
		FLinearColor(0.0f, 1.0f, 0.0f, 1.0f),
		FLinearColor(0.0f, 0.0f, 1.0f, 1.0f),
		FLinearColor(0.5f, 0.5f, 0.0f, 1.0f),
		FLinearColor(0.0f, 0.5f, 0.5f, 1.0f)
	};

	FQualifiedFrameTime CurrentTime = Sequencer->GetLocalTime();

	// Iterate bindings to find mixer tracks and draw skeletons / root bone points
	for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
	{
		TArrayView<TWeakObjectPtr<UObject>> BoundObjects = Sequencer->FindObjectsInCurrentSequence(Binding.GetObjectGuid());

		for (UMovieSceneTrack* Track : Binding.GetTracks())
		{
			if (Track->IsEvalDisabled())
			{
				continue;
			}

			UMovieSceneAnimationMixerTrack* MixerTrack = Cast<UMovieSceneAnimationMixerTrack>(Track);
			if (!MixerTrack)
			{
				continue;
			}

			for (TWeakObjectPtr<> WeakBinding : BoundObjects)
			{
				UObject* BoundObject = WeakBinding.Get();
				if (!BoundObject)
				{
					continue;
				}

				USkeletalMeshComponent* SkelMeshComp = MovieSceneToolHelpers::AcquireSkeletalMeshFromObject(BoundObject);
				if (!SkelMeshComp)
				{
					continue;
				}

				// Invalidate cached poses if the scrub position changed
				FFrameNumber CurrentFrame = CurrentTime.Time.GetFrame();
				if (CurrentFrame != LastRenderedFrame)
				{
					InvalidateAllCachedPoses();
					LastRenderedFrame = CurrentFrame;
				}

				for (UMovieSceneSection* Section : Track->GetAllSections())
				{
					if (!Section || !Section->IsActive())
					{
						continue;
					}

					UMovieSceneRootMotionSettingsDecoration* Decoration = Section->FindDecoration<UMovieSceneRootMotionSettingsDecoration>();
					if (!Decoration)
					{
						continue;
					}

					// Check if this section is in SelectedRootData (for gizmo positioning)
					bool bIsSelected = false;
					for (const FMixerSelectedRootData& SelData : SelectedRootData)
					{
						if (SelData.Section.Get() == Section)
						{
							bIsSelected = true;
							break;
						}
					}

					// Skip sections that aren't showing skeletons and aren't selected
					if (!Decoration->bShowSkeleton && !bIsSelected)
					{
						continue;
					}

					// Clamp to the section's range so we draw the nearest
					// pose even when the playhead is outside the section.
					FFrameNumber EvalFrame = CurrentFrame;
					if (Section->HasStartFrame() && EvalFrame < Section->GetInclusiveStartFrame())
					{
						EvalFrame = Section->GetInclusiveStartFrame();
					}
					else if (Section->HasEndFrame() && EvalFrame > Section->GetExclusiveEndFrame() - 1)
					{
						EvalFrame = Section->GetExclusiveEndFrame() - 1;
					}

					if (PDI)
					{
						FLinearColor SectionColor = FLinearColor(Section->GetColorTint());

						const float Alpha = SectionColor.A;
						SectionColor.A = 1.f;

						FLinearColor BoneColor = Colors[GetTypeHash(Section) % UE_ARRAY_COUNT(Colors)] * (1.f - Alpha) + SectionColor * Alpha;

						FCachedSectionPose& CachedPose = GetOrEvaluateSectionPose(
							Section, MixerTrack, SkelMeshComp, EvalFrame);

						FVector RootLocation = CachedPose.RootBoneLocation;

						// Update cached root transform for gizmo positioning regardless
						// of skeleton visibility
						if (bIsSelected)
						{
							CurrentRootTransform.SetLocation(RootLocation);
						}

						if (Decoration->bShowSkeleton)
						{
							// Draw bones using SkeletalDebugRendering for proper bone shapes
							const USkeletalMesh* SkelMesh = SkelMeshComp->GetSkeletalMeshAsset();
							if (SkelMesh && CachedPose.WorldBoneTransforms.Num() > 0 && CachedPose.ParentBoneIndices.Num() > 0)
							{
								const int32 NumBones = CachedPose.WorldBoneTransforms.Num();

								FSkelDebugDrawConfig DrawConfig;
								DrawConfig.BoneDrawMode = EBoneDrawMode::All;
								DrawConfig.BoneDrawSize = 1.f;
								DrawConfig.bAddHitProxy = false;
								DrawConfig.bForceDraw = true;
								DrawConfig.DefaultBoneColor = BoneColor;
								DrawConfig.AffectedBoneColor = BoneColor;
								DrawConfig.SelectedBoneColor = BoneColor;
								DrawConfig.ParentOfSelectedBoneColor = BoneColor;

								TArray<uint16> RequiredBones;
								RequiredBones.Reserve(NumBones);
								TArray<FLinearColor> BoneColours;
								BoneColours.Reserve(NumBones);
								for (int32 BoneIdx = 0; BoneIdx < NumBones; ++BoneIdx)
								{
									RequiredBones.Add(static_cast<uint16>(BoneIdx));
									BoneColours.Add(BoneColor);
								}

								SkeletalDebugRendering::DrawBones(
									PDI,
									SkelMeshComp->GetComponentLocation(),
									RequiredBones,
									SkelMesh->GetRefSkeleton(),
									CachedPose.WorldBoneTransforms,
									TArray<int32>(),
									BoneColours,
									TArray<TRefCountPtr<HHitProxy>>(),
									DrawConfig
								);
							}

							// Draw root bone point with hit proxy for gizmo selection.
							// Use a brighter color and larger size so it's easy to spot and click.
							FLinearColor RootColor = (BoneColor + FLinearColor::White) * 0.5f;
							RootColor.A = 1.0f;

							if (PDI->IsHitTesting())
							{
								PDI->SetHitProxy(new HMixerEditModeRootHitProxy(Section, SkelMeshComp));
							}
							PDI->DrawPoint(RootLocation, RootColor, 18.f, SDPG_Foreground);
							if (PDI->IsHitTesting())
							{
								PDI->SetHitProxy(nullptr);
							}
						}
					}

				}
			}
		}
	}

}

bool UAnimationMixerTrackEditMode::HandleClick(FEditorViewportClient* InViewportClient, HHitProxy* HitProxy, const FViewportClick& Click)
{
	TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return false;
	}

	const bool bShiftDown = FSlateApplication::Get().GetModifierKeys().IsShiftDown();
	const bool bCtrlDown = FSlateApplication::Get().GetModifierKeys().IsControlDown();

	if (HitProxy && HitProxy->IsA(HMixerEditModeRootHitProxy::StaticGetType()))
	{
		HMixerEditModeRootHitProxy* Proxy = static_cast<HMixerEditModeRootHitProxy*>(HitProxy);

		UMovieSceneSection* Section = Proxy->Section.Get();
		USkeletalMeshComponent* Comp = Proxy->SkelMeshComp.Get();

		if (Section && Comp)
		{
			FMixerSelectedRootData RootData;
			RootData.Section = Section;
			RootData.MeshComp = Comp;
			RootData.Decoration = Section->FindDecoration<UMovieSceneRootMotionSettingsDecoration>();

			if (bCtrlDown)
			{
				// Ctrl-click: toggle the clicked item in the selection
				int32 ExistingIdx = SelectedRootData.IndexOfByPredicate([&RootData](const FMixerSelectedRootData& ExistingData) { return ExistingData == RootData; });
				if (ExistingIdx != INDEX_NONE)
				{
					SelectedRootData.RemoveAt(ExistingIdx);
				}
				else
				{
					SelectedRootData.Add(RootData);
				}
			}
			else if (bShiftDown)
			{
				// Shift-click: add to selection
				if (!SelectedRootData.Contains(RootData))
				{
					SelectedRootData.Add(RootData);
				}
			}
			else
			{
				// Plain click: replace selection
				SelectedRootData.Empty();
				SelectedRootData.Add(RootData);

				if (GEditor)
				{
					GEditor->Exec(GetWorld(), TEXT("SELECT NONE"));
				}
			}
		}
	}
	else
	{
		// Clicked empty space without modifiers: clear selection
		if (!bShiftDown && !bCtrlDown)
		{
			SelectedRootData.Empty();
		}
	}

	return false;
}

void UAnimationMixerTrackEditMode::SelectNone()
{
	SelectedRootData.Empty();
	UBaseLegacyWidgetEdMode::SelectNone();
}

bool UAnimationMixerTrackEditMode::IsSomethingSelected() const
{
	return SelectedRootData.Num() > 0;
}

bool UAnimationMixerTrackEditMode::IsTrailKeySelected() const
{
	TSharedPtr<FAnimMixerTrailHierarchy> Hierarchy = WeakTrailHierarchy.Pin();
	return Hierarchy && Hierarchy->IsAnythingSelected();
}

bool UAnimationMixerTrackEditMode::UsesTransformWidget() const
{
	return IsSomethingSelected() && !IsTrailKeySelected();
}

bool UAnimationMixerTrackEditMode::UsesTransformWidget(UE::Widget::EWidgetMode CheckMode) const
{
	return IsSomethingSelected() && !IsTrailKeySelected();
}

FVector UAnimationMixerTrackEditMode::GetWidgetLocation() const
{
	if (IsSomethingSelected() && WeakSequencer.IsValid())
	{
		FQualifiedFrameTime CurrentTime = WeakSequencer.Pin()->GetLocalTime();
		for (const FMixerSelectedRootData& Data : SelectedRootData)
		{
			if (Data.Section.IsValid() && Data.Section->GetRange().Contains(CurrentTime.Time.GetFrame()))
			{
				return CurrentRootTransform.GetLocation();
			}
		}
	}
	return UBaseLegacyWidgetEdMode::GetWidgetLocation();
}

bool UAnimationMixerTrackEditMode::ShouldDrawWidget() const
{
	return IsSomethingSelected() && !IsTrailKeySelected();
}

EAxisList::Type UAnimationMixerTrackEditMode::GetWidgetAxisToDraw(UE::Widget::EWidgetMode InWidgetMode) const
{
	// Only draw widget axes when a root control point is selected
	// (not when a trail key is selected or nothing is selected)
	if (IsSomethingSelected() && !IsTrailKeySelected())
	{
		return EAxisList::All;
	}
	return EAxisList::None;
}

bool UAnimationMixerTrackEditMode::GetCustomDrawingCoordinateSystem(FMatrix& OutMatrix, void* InData)
{
	if (IsSomethingSelected())
	{
		OutMatrix = CurrentRootTransform.ToMatrixNoScale().RemoveTranslation();
		return true;
	}
	return false;
}

bool UAnimationMixerTrackEditMode::GetCustomInputCoordinateSystem(FMatrix& OutMatrix, void* InData)
{
	return GetCustomDrawingCoordinateSystem(OutMatrix, InData);
}

bool UAnimationMixerTrackEditMode::IsCompatibleWith(FEditorModeID OtherModeID) const
{
	return true;
}

bool UAnimationMixerTrackEditMode::BeginDragInternal()
{
	if (bIsTransacting)
	{
		return false;
	}

	bIsTransacting = IsSomethingSelected();
	bManipulatorMadeChange = false;
	if (bIsTransacting)
	{
		DragStates.Reset();
		if (TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin())
		{
			for (const FMixerSelectedRootData& Data : SelectedRootData)
			{
				if (Data.Section.IsValid() && Data.Decoration.IsValid())
				{
					DragStates.Add(FObjectKey(Data.Section.Get())).SnapshotFromDecoration(Data.Decoration.Get(), Sequencer->GetLocalTime().Time);
				}
			}
		}
	}
	return bIsTransacting;
}

TArray<FMixerSelectedRootData> UAnimationMixerTrackEditMode::GetDraggedRootsInTimeOrder() const
{
	TArray<FMixerSelectedRootData> Roots;
	for (const FMixerSelectedRootData& Data : SelectedRootData)
	{
		if (Data.Section.IsValid() && Data.Decoration.IsValid() && DragStates.Contains(FObjectKey(Data.Section.Get())))
		{
			Roots.Add(Data);
		}
	}
	auto StartOf = [](const FMixerSelectedRootData& Data)
	{
		return Data.Section->HasStartFrame() ? Data.Section->GetInclusiveStartFrame() : FFrameNumber(TNumericLimits<int32>::Lowest());
	};
	Algo::StableSortBy(Roots, StartOf);
	return Roots;
}

void UAnimationMixerTrackEditMode::ApplyRootDrag(const FVector& WorldDrag, const FRotator& WorldRot)
{
	TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!bIsTransacting || !Sequencer || (WorldDrag.IsZero() && WorldRot.IsZero()))
	{
		return;
	}

	if (!bManipulatorMadeChange)
	{
		bManipulatorMadeChange = true;
		GEditor->BeginTransaction(LOCTEXT("MoveMixerRootTransaction", "Move Mixer Root Control"));
	}

	// Manipulator drag always keys regardless of AutoKey; without a key the channel
	// has no way to reflect the drag and the gizmo would visually freeze.
	const bool bShouldAutoKey = true;
	const FFrameNumber KeyTime = Sequencer->GetLocalTime().Time.GetFrame();
	const TArray<FMixerSelectedRootData> Roots = GetDraggedRootsInTimeOrder();

	// A section can be anchored where an earlier one ends (AccumulatedOffset), so editing the earlier one moves it
	// too. Each section moves by the drag from where it was before the step, less what earlier edits moved it.
	TArray<FVector, TInlineAllocator<4>> Before;
	if (Roots.Num() > 1 && !WorldDrag.IsZero())
	{
		for (const FMixerSelectedRootData& Data : Roots)
		{
			Before.Add(EvaluateDragFrame(Sequencer, Data.Section.Get(), KeyTime).RenderedRootLocation);
		}
	}

	for (int32 Index = 0; Index < Roots.Num(); ++Index)
	{
		const FMixerSelectedRootData& Data = Roots[Index];
		FOffsetDragState& State = DragStates.FindChecked(FObjectKey(Data.Section.Get()));
		const FVector SectionDrag = Before.IsEmpty()
			? WorldDrag
			: Before[Index] + WorldDrag - EvaluateDragFrame(Sequencer, Data.Section.Get(), KeyTime).RenderedRootLocation;
		ApplyOffsetDragStep(Sequencer, Data.Section.Get(), Data.Decoration.Get(), KeyTime, State, SectionDrag, WorldRot, bShouldAutoKey);
	}

	// Request trail rebake so the path redraws during the drag
	if (TSharedPtr<FAnimMixerTrailHierarchy> Hierarchy = WeakTrailHierarchy.Pin())
	{
		Hierarchy->RequestRebakeAll();
	}

	Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
	InvalidateAllCachedPoses();
}

bool UAnimationMixerTrackEditMode::EndDragInternal()
{
	if (bIsTransacting)
	{
		if (bManipulatorMadeChange)
		{
			bManipulatorMadeChange = false;

			TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
			if (Sequencer)
			{
				// Where the drag left every root, before settling any: settling a section moves those anchored where
				// it ends, so they are settled after it, back to where the drag left them.
				const FFrameNumber KeyTime = Sequencer->GetLocalTime().Time.GetFrame();
				const TArray<FMixerSelectedRootData> Roots = GetDraggedRootsInTimeOrder();
				TArray<FVector, TInlineAllocator<4>> Dropped;
				for (const FMixerSelectedRootData& Data : Roots)
				{
					Dropped.Add(EvaluateDragFrame(Sequencer, Data.Section.Get(), KeyTime).RenderedRootLocation);
				}
				for (int32 Index = 0; Index < Roots.Num(); ++Index)
				{
					SettleOffsetKeys(Sequencer, Roots[Index].Section.Get(), Roots[Index].Decoration.Get(), KeyTime, /*bShouldAutoKey*/ true, Dropped[Index]);
				}
			}

			GEditor->EndTransaction();

			InvalidateOffsetCacheForSelection();
			InvalidateAllCachedPoses();

			if (Sequencer)
			{
				Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
			}
		}
		DragStates.Reset();
		bIsTransacting = false;
		return true;
	}
	bManipulatorMadeChange = false;
	return false;
}

void UAnimationMixerTrackEditMode::InvalidateOffsetCacheForSelection()
{
	TSet<UMovieSceneAnimationMixerTrack*> InvalidatedTracks;
	for (const FMixerSelectedRootData& Data : SelectedRootData)
	{
		if (UMovieSceneAnimationMixerTrack* MixerTrack = Data.Section.IsValid() ? Data.Section->GetTypedOuter<UMovieSceneAnimationMixerTrack>() : nullptr)
		{
			bool bAlreadyInSet = false;
			InvalidatedTracks.Add(MixerTrack, &bAlreadyInSet);
			if (!bAlreadyInSet)
			{
				MixerTrack->InvalidateAccumulatedOffsetCache();
			}
		}
	}
}

bool UAnimationMixerTrackEditMode::StartTracking(FEditorViewportClient* InViewportClient, FViewport* InViewport)
{
	return BeginDragInternal();
}

bool UAnimationMixerTrackEditMode::EndTracking(FEditorViewportClient* InViewportClient, FViewport* InViewport)
{
	return EndDragInternal();
}

bool UAnimationMixerTrackEditMode::BeginTransform(const FGizmoState& InState)
{
	return BeginDragInternal();
}

bool UAnimationMixerTrackEditMode::EndTransform(const FGizmoState& InState)
{
	return EndDragInternal();
}

bool UAnimationMixerTrackEditMode::InputDelta(FEditorViewportClient* InViewportClient, FViewport* InViewport, FVector& InDrag, FRotator& InRot, FVector& InScale)
{
	const bool bCtrlDown = InViewport->KeyState(EKeys::LeftControl) || InViewport->KeyState(EKeys::RightControl);
	const bool bShiftDown = InViewport->KeyState(EKeys::LeftShift) || InViewport->KeyState(EKeys::RightShift);
	const bool bAltDown = InViewport->KeyState(EKeys::LeftAlt) || InViewport->KeyState(EKeys::RightAlt);
	const bool bMouseButtonDown = InViewport->KeyState(EKeys::LeftMouseButton);

	const UE::Widget::EWidgetMode WidgetMode = InViewportClient->GetWidgetMode();
	const EAxisList::Type CurrentAxis = InViewportClient->GetCurrentWidgetAxis();

	TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (bIsTransacting && Sequencer && bMouseButtonDown && !bCtrlDown && !bShiftDown && !bAltDown && CurrentAxis != EAxisList::None)
	{
		const bool bDoRotation = !InRot.IsZero() && (WidgetMode == UE::Widget::WM_Rotate || WidgetMode == UE::Widget::WM_TranslateRotateZ);
		const bool bDoTranslation = !InDrag.IsZero() && (WidgetMode == UE::Widget::WM_Translate || WidgetMode == UE::Widget::WM_TranslateRotateZ);

		if (bDoRotation || bDoTranslation)
		{
			// Feed only the deltas the active widget produced this frame.
			ApplyRootDrag(bDoTranslation ? InDrag : FVector::ZeroVector, bDoRotation ? InRot : FRotator::ZeroRotator);
			return true;
		}
	}
	return false;
}

USkeletalMeshComponent* UAnimationMixerTrackEditMode::FindSkelMeshForSection(UMovieSceneSection* Section) const
{
	TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer || !Section)
	{
		return nullptr;
	}

	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		return nullptr;
	}

	const UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!MovieScene)
	{
		return nullptr;
	}

	UMovieSceneTrack* OwnerTrack = Section->GetTypedOuter<UMovieSceneTrack>();
	if (!OwnerTrack)
	{
		return nullptr;
	}

	for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
	{
		for (UMovieSceneTrack* Track : Binding.GetTracks())
		{
			if (Track == OwnerTrack)
			{
				TArrayView<TWeakObjectPtr<UObject>> BoundObjects = Sequencer->FindObjectsInCurrentSequence(Binding.GetObjectGuid());
				for (TWeakObjectPtr<> WeakObj : BoundObjects)
				{
					if (UObject* Obj = WeakObj.Get())
					{
						if (USkeletalMeshComponent* SkelMesh = MovieSceneToolHelpers::AcquireSkeletalMeshFromObject(Obj))
						{
							return SkelMesh;
						}
					}
				}
				return nullptr;
			}
		}
	}

	return nullptr;
}

void UAnimationMixerTrackEditMode::OnSequencerSectionSelectionChanged(TArray<UMovieSceneSection*> SelectedSections)
{
	TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer)
	{
		return;
	}

	// Build the new selection from sections that have a root motion decoration
	TArray<FMixerSelectedRootData> NewSelection;
	for (UMovieSceneSection* Section : SelectedSections)
	{
		if (!Section || !Section->IsActive())
		{
			continue;
		}

		UMovieSceneRootMotionSettingsDecoration* Decoration = Section->FindDecoration<UMovieSceneRootMotionSettingsDecoration>();
		if (!Decoration)
		{
			continue;
		}

		UMovieSceneAnimationMixerTrack* MixerTrack = Section->GetTypedOuter<UMovieSceneAnimationMixerTrack>();
		if (!MixerTrack)
		{
			continue;
		}

		USkeletalMeshComponent* SkelMesh = FindSkelMeshForSection(Section);
		if (!SkelMesh)
		{
			continue;
		}

		FMixerSelectedRootData RootData;
		RootData.Section = Section;
		RootData.MeshComp = SkelMesh;
		RootData.Decoration = Decoration;
		NewSelection.Add(MoveTemp(RootData));
	}

	SelectedRootData = MoveTemp(NewSelection);

	if (SelectedRootData.Num() > 0)
	{
		EnsureWidgetPriority();
	}
}

void UAnimationMixerTrackEditMode::KeyOffsetChannels(
	UMovieSceneRootMotionSettingsDecoration* Decoration,
	const FVector& LocationOffset,
	const FRotator& RotationOffset,
	FFrameNumber KeyTime,
	const bool bShouldAutoKey,
	const bool bKeyLocation,
	const bool bKeyRotation,
	const uint8 LocationAxes,
	const uint8 RotationAxes)
{
	if (!Decoration)
	{
		return;
	}

	Decoration->Modify();

	auto SetKey = [KeyTime, bShouldAutoKey](FMovieSceneDoubleChannel& Channel, double Value)
	{
		SetOffsetKey(Channel, KeyTime, Value, bShouldAutoKey);
	};

	// Adding a key re-tangents the curve around it, so a channel the edit does not change is left alone.
	if (bKeyLocation)
	{
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			if (LocationAxes & (1 << Axis))
			{
				SetKey(Decoration->Location[Axis], LocationOffset[Axis]);
			}
		}
	}
	if (bKeyRotation)
	{
		const double Rotation[3] = { RotationOffset.Roll, RotationOffset.Pitch, RotationOffset.Yaw };
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			if (RotationAxes & (1 << Axis))
			{
				SetKey(Decoration->Rotation[Axis], Rotation[Axis]);
			}
		}
	}

	// If the current mode is Asset (no offsets), switch to Offset so the keyed values take effect.
	// All other modes (Offset, Override, AccumulatedOffset, BoneMatch) already apply offsets additively.
	if (Decoration->GetRootTransformMode() == EMovieSceneRootMotionTransformMode::Asset)
	{
		UE::Sequencer::AnimMixerRootMotion::SetRootTransformMode(*Decoration, EMovieSceneRootMotionTransformMode::Offset);
	}
}

void UAnimationMixerTrackEditMode::SetOffsetKey(FMovieSceneDoubleChannel& Channel, FFrameNumber KeyTime, double Value, bool bShouldAutoKey, bool bRetangent)
{
	TMovieSceneChannelData<FMovieSceneDoubleValue> ChannelData = Channel.GetData();
	int32 ExistingIndex = ChannelData.FindKey(KeyTime);
	if (ExistingIndex != INDEX_NONE)
	{
		// Always edit an existing key at the playhead - the user is directly adjusting that key's value.
		ChannelData.GetValues()[ExistingIndex].Value = Value;
	}
	else if (bShouldAutoKey && ChannelData.GetTimes().Num() > 0)
	{
		// Add the key on the curve and set its tangents there, then move it like an existing key. The curve then
		// depends linearly on the value, which is what a drag maps through (see FOffsetDragState::ComputeOffsetToWorld).
		double CurrentValue = Value;
		Channel.Evaluate(FFrameTime(KeyTime), CurrentValue);
		FMovieSceneDoubleValue KeyValue(CurrentValue);
		KeyValue.InterpMode = RCIM_Cubic;
		KeyValue.TangentMode = RCTM_Auto;
		const int32 NewIndex = ChannelData.AddKey(KeyTime, KeyValue);
		Channel.AutoSetTangents();
		ChannelData.GetValues()[NewIndex].Value = Value;
	}
	else
	{
		Channel.SetDefault(Value);
	}

	if (bRetangent)
	{
		Channel.AutoSetTangents();
	}
}

UE::Sequencer::FOffsetDragFrame UAnimationMixerTrackEditMode::EvaluateDragFrame(const TSharedPtr<ISequencer>& Sequencer, UMovieSceneSection* Section, FFrameNumber Frame)
{
	UE::Sequencer::FOffsetDragFrame DragFrame;
	UMovieSceneAnimationMixerTrack* MixerTrack = Section ? Section->GetTypedOuter<UMovieSceneAnimationMixerTrack>() : nullptr;
	UMovieSceneEntitySystemLinker* Linker = Sequencer ? Sequencer->GetEvaluationTemplate().GetEntitySystemLinker() : nullptr;
	if (!MixerTrack || !Linker)
	{
		return DragFrame;
	}

	using namespace UE::MovieScene::AnimMixerBakeEvaluation;

	FBakeFilter SoloFilter;
	SoloFilter.IncludeOnlySections.Add(FObjectKey(Section));
	const FBakeResult Result = EvaluateAtTime(Linker, UE::Sequencer::GetFocusedBakeSequence(Sequencer), MixerTrack, FFrameTime(Frame), SoloFilter);
	if (Result.IsValid())
	{
		DragFrame.AnimSpaceAccumulatedTransform = Result.AnimSpaceAccumulatedTransform;
		DragFrame.AnimRootToWorld = Result.AnimRootToWorld;
		DragFrame.RenderedRootLocation = Result.RenderedRootTransform.GetTranslation();
	}
	return DragFrame;
}

void UAnimationMixerTrackEditMode::ApplyOffsetDragStep(
	const TSharedPtr<ISequencer>& Sequencer,
	UMovieSceneSection* Section,
	UMovieSceneRootMotionSettingsDecoration* Decoration,
	FFrameNumber KeyTime,
	FOffsetDragState& DragState,
	const FVector& WorldDrag,
	const FRotator& WorldRot,
	bool bShouldAutoKey)
{
	UMovieSceneAnimationMixerTrack* MixerTrack = Section ? Section->GetTypedOuter<UMovieSceneAnimationMixerTrack>() : nullptr;
	if (!MixerTrack || !Decoration)
	{
		return;
	}

	// Turn first, so the translation below maps through the anchors the turn produces.
	if (!WorldRot.IsZero())
	{
		DragState.AccumulateWorldDelta(FVector::ZeroVector, WorldRot, FOffsetDragMapping());
		const uint8 TurnedAxes = (WorldRot.Roll != 0.0 ? 0b001 : 0) | (WorldRot.Pitch != 0.0 ? 0b010 : 0) | (WorldRot.Yaw != 0.0 ? 0b100 : 0);
		KeyOffsetChannels(Decoration, DragState.GetCurrentLocationOffset(), DragState.GetCurrentRotationOffset(), KeyTime, bShouldAutoKey,
			/*bKeyLocation*/ false, /*bKeyRotation*/ true, /*LocationAxes*/ 0, TurnedAxes);
		MixerTrack->InvalidateAccumulatedOffsetCache();
	}

	if (!WorldDrag.IsZero())
	{
		// Map the world-space drag into the offset's space through the section evaluated at the keyed frame (see
		// AccumulateWorldDelta), which rebuilds the anchors the turn above changed.
		const FOffsetDragFrame Frame = EvaluateDragFrame(Sequencer, Section, KeyTime);
		uint8 EditedAxes = 0;
		DragState.AccumulatedLocalDrag += FOffsetDragState::SolveKeyedOffsetDelta(Section, Decoration, KeyTime,
			DragState.GetCurrentLocationOffset(), bShouldAutoKey, Frame, /*bRetangent*/ false, WorldDrag, EditedAxes);
		KeyOffsetChannels(Decoration, DragState.GetCurrentLocationOffset(), DragState.GetCurrentRotationOffset(), KeyTime, bShouldAutoKey,
			/*bKeyLocation*/ true, /*bKeyRotation*/ false, EditedAxes);
		MixerTrack->InvalidateAccumulatedOffsetCache();
	}
}

void UAnimationMixerTrackEditMode::SettleOffsetKeys(
	const TSharedPtr<ISequencer>& Sequencer,
	UMovieSceneSection* Section,
	UMovieSceneRootMotionSettingsDecoration* Decoration,
	FFrameNumber KeyTime,
	bool bShouldAutoKey,
	TOptional<FVector> DroppedRoot)
{
	UMovieSceneAnimationMixerTrack* MixerTrack = Section ? Section->GetTypedOuter<UMovieSceneAnimationMixerTrack>() : nullptr;
	if (!MixerTrack || !Decoration)
	{
		return;
	}

	TArray<FMovieSceneDoubleChannel*, TInlineAllocator<6>> KeyedChannels;
	for (FMovieSceneDoubleChannel* Channel : { &Decoration->Location[0], &Decoration->Location[1], &Decoration->Location[2],
		&Decoration->Rotation[0], &Decoration->Rotation[1], &Decoration->Rotation[2] })
	{
		if (Channel->GetData().FindKey(KeyTime) != INDEX_NONE)
		{
			KeyedChannels.Add(Channel);
		}
	}
	if (KeyedChannels.IsEmpty())
	{
		return;
	}

	// Where the drag left the root.
	const FVector Target = DroppedRoot.IsSet() ? DroppedRoot.GetValue() : EvaluateDragFrame(Sequencer, Section, KeyTime).RenderedRootLocation;

	Decoration->Modify();
	for (FMovieSceneDoubleChannel* Channel : KeyedChannels)
	{
		Channel->AutoSetTangents();
	}

	// Re-tangenting reshapes the curves at the loop boundaries before KeyTime, which moves the root there. Solve for
	// the location keys that put it back: each Newton step maps the remaining error through the re-tangented curves.
	constexpr int32 MaxSteps = 4;
	constexpr double Tolerance = 1.e-3;
	for (int32 StepIndex = 0; StepIndex < MaxSteps; ++StepIndex)
	{
		MixerTrack->InvalidateAccumulatedOffsetCache();
		const FOffsetDragFrame Frame = EvaluateDragFrame(Sequencer, Section, KeyTime);
		const FVector Error = Target - Frame.RenderedRootLocation;
		if (Error.Size() <= Tolerance)
		{
			break;
		}

		FVector Offset = FVector::ZeroVector;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			Decoration->Location[Axis].Evaluate(FFrameTime(KeyTime), Offset[Axis]);
		}
		uint8 EditedAxes = 0;
		const FVector Delta = FOffsetDragState::SolveKeyedOffsetDelta(Section, Decoration, KeyTime, Offset, bShouldAutoKey, Frame,
			/*bRetangent*/ true, Error, EditedAxes);
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			if (EditedAxes & (1 << Axis))
			{
				SetOffsetKey(Decoration->Location[Axis], KeyTime, Offset[Axis] + Delta[Axis], bShouldAutoKey, /*bRetangent*/ true);
			}
		}
	}
	MixerTrack->InvalidateAccumulatedOffsetCache();
}

UAnimationMixerTrackEditMode::FCachedSectionPose& UAnimationMixerTrackEditMode::GetOrEvaluateSectionPose(
	UMovieSceneSection* Section,
	UMovieSceneAnimationMixerTrack* MixerTrack,
	USkeletalMeshComponent* SkelMeshComp,
	FFrameNumber CurrentFrame)
{
	FObjectKey SectionKey(Section);
	FCachedSectionPose* Existing = CachedSectionPoses.Find(SectionKey);

	// Return the cached pose if it was evaluated at the current frame. Validity is
	// gated on the retained reference-pose handle rather than Pose.IsValid(), which
	// would dereference the pose's raw reference-pose pointer.
	if (Existing && Existing->CachedAtFrame == CurrentFrame && Existing->RefPoseHandle.IsValid())
	{
		return *Existing;
	}

	// Evaluate the section's pose in isolation
	FCachedSectionPose& CachedPose = CachedSectionPoses.FindOrAdd(SectionKey);
	CachedPose.CachedAtFrame = CurrentFrame;
	CachedPose.WorldBoneTransforms.Reset();
	CachedPose.RootBoneLocation = SkelMeshComp->GetComponentLocation();
	CachedPose.Pose = UE::UAF::FLODPoseHeap();
	CachedPose.RefPoseHandle = UE::UAF::FDataHandle();

	TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return CachedPose;
	}

	UMovieSceneEntitySystemLinker* Linker = Sequencer->GetEvaluationTemplate().GetEntitySystemLinker();
	if (!Linker)
	{
		return CachedPose;
	}

	using namespace UE::MovieScene::AnimMixerBakeEvaluation;

	const auto BakeSequence = UE::Sequencer::GetFocusedBakeSequence(Sequencer);

	FBakeFilter SoloFilter;
	SoloFilter.IncludeOnlySections.Add(FObjectKey(Section));

	// Hold the reference pose for this cache entry's lifetime. The baked pose keeps
	// only a raw FReferencePose*, which the data registry frees and regenerates on a
	// required-bones change (e.g. an LOD change). Bone metadata is read through this
	// handle and the loop is sized from the pose's own buffer, so the raw pointer is
	// never dereferenced.
	UE::UAF::FDataHandle RefPoseHandle =
		UE::UAF::FDataRegistry::Get()->GetOrGenerateReferencePose(SkelMeshComp);

	FBakeResult PoseResult = EvaluateAtTime(Linker, BakeSequence, MixerTrack, FFrameTime(CurrentFrame), SoloFilter);

	if (!PoseResult.IsValid())
	{
		return CachedPose;
	}

	CachedPose.RootMotionTransform = PoseResult.RootMotionTransform;
	CachedPose.RenderedRootTransform = PoseResult.RenderedRootTransform;
	CachedPose.bComponentSpaceRoot = PoseResult.bComponentSpaceRoot;
	CachedPose.Pose = MoveTemp(PoseResult.Pose);
	CachedPose.RefPoseHandle = MoveTemp(RefPoseHandle);

	// Bound by the pose's own transform buffer rather than GetNumBones(), which
	// re-queries the reference pose. The data registry can release and regenerate
	// that reference pose between evaluations (e.g. an LOD change), leaving its bone
	// count out of step with the buffer the bake produced.
	const int32 NumBones = CachedPose.Pose.LocalTransformsView.Num();
	if (NumBones > 0)
	{
		// Use where the bake says the root renders as the base for world-space bone
		// computation. This positions the skeleton at the correct root location for the
		// evaluated time, which matters for out-of-range sections that are clamped to
		// their nearest edge rather than drawn at the current playhead. A component-space
		// root renders as the root bone itself; otherwise the root bone sits under it.
		const FTransform ComponentTransform = CachedPose.RenderedRootTransform;
		const bool bUseRenderedRoot = CachedPose.bComponentSpaceRoot;

		const TArrayView<const FBoneIndexType> ParentMap =
			CachedPose.RefPoseHandle.GetRef<UE::UAF::FReferencePose>()
				.GetLODBoneIndexToParentLODBoneIndexMap(CachedPose.Pose.LODLevel);

		CachedPose.ParentBoneIndices.SetNum(NumBones);
		for (int32 BoneIdx = 0; BoneIdx < NumBones; ++BoneIdx)
		{
			if (ParentMap.IsValidIndex(BoneIdx))
			{
				FBoneIndexType Parent = ParentMap[BoneIdx];
				CachedPose.ParentBoneIndices[BoneIdx] = (Parent != INVALID_BONE_INDEX) ? (int32)Parent : INDEX_NONE;
			}
			else
			{
				CachedPose.ParentBoneIndices[BoneIdx] = INDEX_NONE;
			}
		}

		CachedPose.WorldBoneTransforms.SetNum(NumBones);

		for (int32 BoneIdx = 0; BoneIdx < NumBones; ++BoneIdx)
		{
			int32 ParentIdx = CachedPose.ParentBoneIndices[BoneIdx];
			FTransform LocalTransform = (FTransform)CachedPose.Pose.LocalTransformsView[BoneIdx];
			LocalTransform.NormalizeRotation();

			if (ParentIdx == INDEX_NONE)
			{
				CachedPose.WorldBoneTransforms[BoneIdx] = bUseRenderedRoot ? ComponentTransform : LocalTransform * ComponentTransform;
			}
			else if (ParentIdx < NumBones)
			{
				CachedPose.WorldBoneTransforms[BoneIdx] = LocalTransform * CachedPose.WorldBoneTransforms[ParentIdx];
			}
			else
			{
				CachedPose.WorldBoneTransforms[BoneIdx] = ComponentTransform;
			}
		}

		CachedPose.RootBoneLocation = CachedPose.WorldBoneTransforms[0].GetLocation();
	}

	return CachedPose;
}

void UAnimationMixerTrackEditMode::InvalidateAllCachedPoses()
{
	CachedSectionPoses.Reset();
}

void UAnimationMixerTrackEditMode::OnMovieSceneDataChanged(EMovieSceneDataChangeType DataChangeType)
{
	InvalidateAllCachedPoses();
}

void UAnimationMixerTrackEditMode::OnEditorModeIDChanged(const FEditorModeID& ModeID, bool bIsEnteringMode)
{
	if (bReorderingSelf || !bIsEnteringMode || ModeID == ModeName || SelectedRootData.Num() == 0)
	{
		return;
	}

	EnsureWidgetPriority();
}

void UAnimationMixerTrackEditMode::EnsureWidgetPriority()
{
	if (!Owner)
	{
		return;
	}

	TGuardValue<bool> Guard(bReorderingSelf, true);

	// Deactivate moves us to PendingDeactivateModes; the subsequent Activate finds us
	// there and re-appends without calling Exit/Enter (those only fire from Tick).
	Owner->DeactivateMode(ModeName);
	Owner->ActivateMode(ModeName);
}

#undef LOCTEXT_NAMESPACE
