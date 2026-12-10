// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GizmoEdModeInterface.h"
#include "Components/SkeletalMeshComponent.h"
#include "Tools/LegacyEdModeWidgetHelpers.h"
#include "HitProxies.h"
#include "ISequencer.h"
#include "LODPose.h"
#include "UAFDataRegistryTypes.h"
#include "UObject/ObjectKey.h"
#include "UObject/WeakObjectPtr.h"

#include "AnimationMixerTrackEditMode.generated.h"

class UMovieSceneAnimationMixerTrack;
class UMovieSceneRootMotionSettingsDecoration;
class UMovieSceneSection;
struct FMovieSceneDoubleChannel;
enum class EMovieSceneDataChangeType;


// Hit proxy for clicking on root bone points rendered by the mixer edit mode
struct HMixerEditModeRootHitProxy : public HHitProxy
{
	DECLARE_HIT_PROXY();

	TWeakObjectPtr<UMovieSceneSection> Section;
	TWeakObjectPtr<USkeletalMeshComponent> SkelMeshComp;

	HMixerEditModeRootHitProxy(UMovieSceneSection* InSection, USkeletalMeshComponent* InComp)
		: HHitProxy(HPP_Foreground)
		, Section(InSection)
		, SkelMeshComp(InComp)
	{}
};

namespace UE::Sequencer
{

class FAnimMixerTrailHierarchy;

// What a drag needs from an evaluation of the section at the keyed frame (see AnimMixerBakeEvaluation::FBakeResult).
struct FOffsetDragFrame
{
	// The anchor the section's root was multiplied by at that frame.
	FTransform AnimSpaceAccumulatedTransform = FTransform::Identity;
	// How a change in the anchored root's translation moves the rendered root, as a row-vector matrix.
	FMatrix AnimRootToWorld = FMatrix::Identity;
	// Where the root renders at that frame.
	FVector RenderedRootLocation = FVector::ZeroVector;
};

// How a drag's key edit at a frame moves the rendered root there (see FOffsetDragState::ComputeOffsetToWorld).
struct FOffsetDragMapping
{
	// Root movement per unit change of the keyed location offset. Row vectors: root delta = offset delta * matrix.
	FMatrix OffsetToWorld = FMatrix::Identity;
	// How far the root moves when the edit first adds a key at the frame, before its value changes: adding a key
	// re-tangents the curve around it.
	FVector KeyInsertionShift = FVector::ZeroVector;
};

// Tracks accumulated drag state for offset channel keying.
// Shared between the edit mode (root control gizmo) and trail key tool (trail gizmo).
struct FOffsetDragState
{
	FVector DragStartLocationOffset = FVector::ZeroVector;
	FRotator DragStartRotationOffset = FRotator::ZeroRotator;
	FVector AccumulatedLocalDrag = FVector::ZeroVector;
	FRotator AccumulatedLocalRot = FRotator::ZeroRotator;

	void Reset()
	{
		DragStartLocationOffset = FVector::ZeroVector;
		DragStartRotationOffset = FRotator::ZeroRotator;
		AccumulatedLocalDrag = FVector::ZeroVector;
		AccumulatedLocalRot = FRotator::ZeroRotator;
	}

	// Snapshot the current offset channel values at a given time
	void SnapshotFromDecoration(UMovieSceneRootMotionSettingsDecoration* Decoration, FFrameTime Time);

	// Accumulate a world-space gizmo delta into the running offset: the offset change that moves the root by
	// WorldDrag, less any shift from adding the key (see SolveOffsetDelta). Rotation is authored in world axes.
	void AccumulateWorldDelta(const FVector& WorldDrag, const FRotator& WorldRot, const FOffsetDragMapping& Mapping);

	// The offset change Delta with Delta * OffsetToWorld = RootDelta: exact through the inverse when every direction
	// of the root can be reached. A direction the offset moves the root less than a thousandth as far as the
	// strongest one counts as unreachable, so the result is the smallest change that comes closest (the
	// pseudo-inverse) rather than a disproportionately large one.
	static FVector SolveOffsetDelta(const FMatrix& OffsetToWorld, const FVector& RootDelta);

	// How changing the location offset that a drag keys at KeyTime, from LocationOffset, moves the rendered root at
	// KeyTime.
	//
	// The offset reaches the root at KeyTime directly, through the anchor there, and through every loop anchor
	// before it, which is rebuilt from the offset one tick before its loop starts (A_n = Offset^-1 * LoopDelta *
	// Offset * A_n-1). Changing the offset's translation by d at that tick moves the root by d * (A_n-1 - A_n), linear
	// parts only. Each term is weighted by how much the key edit (UAnimationMixerTrackEditMode::SetOffsetKey, with
	// bRetangent) changes the curve at that time, per axis.
	static FOffsetDragMapping ComputeOffsetToWorld(
		UMovieSceneSection* Section,
		UMovieSceneRootMotionSettingsDecoration* Decoration,
		FFrameNumber KeyTime,
		const FVector& LocationOffset,
		bool bShouldAutoKey,
		const FOffsetDragFrame& Frame,
		bool bRetangent = false,
		uint8 EditedAxes = 0b111);

	// The location offset change that moves the root at KeyTime by RootDelta through the key edit there (see
	// ComputeOffsetToWorld). An axis the solve leaves unchanged is not edited, since adding its key would re-tangent
	// its curve, so the other axes are solved again without it. OutEditedAxes gets the axes to key, one bit each.
	static FVector SolveKeyedOffsetDelta(
		UMovieSceneSection* Section,
		UMovieSceneRootMotionSettingsDecoration* Decoration,
		FFrameNumber KeyTime,
		const FVector& LocationOffset,
		bool bShouldAutoKey,
		const FOffsetDragFrame& Frame,
		bool bRetangent,
		const FVector& RootDelta,
		uint8& OutEditedAxes);

	FVector GetCurrentLocationOffset() const { return DragStartLocationOffset + AccumulatedLocalDrag; }
	FRotator GetCurrentRotationOffset() const { return DragStartRotationOffset + AccumulatedLocalRot; }
};

// Tracks which section/mesh/decoration is selected for gizmo interaction
struct FMixerSelectedRootData
{
	TWeakObjectPtr<UMovieSceneSection> Section;
	TWeakObjectPtr<USkeletalMeshComponent> MeshComp;
	TWeakObjectPtr<UMovieSceneRootMotionSettingsDecoration> Decoration;

	bool operator==(const FMixerSelectedRootData& Other) const
	{
		return Section == Other.Section && MeshComp == Other.MeshComp;
	}
};

} // namespace UE::Sequencer

// Edit mode for animation mixer tracks providing trajectory drawing,
// per-section skeleton visualization, and gizmo-based root motion offset keying.
UCLASS()
class UAnimationMixerTrackEditMode : public UBaseLegacyWidgetEdMode, public IGizmoEdModeInterface
{
	GENERATED_BODY()
public:
	static FEditorModeID ModeName;

	UAnimationMixerTrackEditMode();

	// UEdMode interface
	virtual void Enter() override;
	virtual void Exit() override;
	virtual bool IsCompatibleWith(FEditorModeID OtherModeID) const override;
	virtual void SelectNone() override;

	// ILegacyEdModeViewportInterface
	virtual void Tick(FEditorViewportClient* ViewportClient, float DeltaTime) override;
	virtual void Render(const FSceneView* View, FViewport* Viewport, FPrimitiveDrawInterface* PDI) override;
	virtual bool HandleClick(FEditorViewportClient* InViewportClient, HHitProxy* HitProxy, const FViewportClick& Click) override;
	virtual bool InputDelta(FEditorViewportClient* InViewportClient, FViewport* InViewport, FVector& InDrag, FRotator& InRot, FVector& InScale) override;
	virtual bool StartTracking(FEditorViewportClient* InViewportClient, FViewport* InViewport) override;
	virtual bool EndTracking(FEditorViewportClient* InViewportClient, FViewport* InViewport) override;
	virtual bool BeginTransform(const FGizmoState& InState) override;
	virtual bool EndTransform(const FGizmoState& InState) override;
	virtual bool RequiresLegacyViewportInteractions() const override { return false; }

	// ILegacyEdModeWidgetInterface
	virtual bool UsesToolkits() const override { return false; }
	virtual bool UsesTransformWidget() const override;
	virtual bool UsesTransformWidget(UE::Widget::EWidgetMode CheckMode) const override;
	virtual FVector GetWidgetLocation() const override;
	virtual bool ShouldDrawWidget() const override;
	virtual EAxisList::Type GetWidgetAxisToDraw(UE::Widget::EWidgetMode InWidgetMode) const override;
	virtual bool GetCustomDrawingCoordinateSystem(FMatrix& OutMatrix, void* InData) override;
	virtual bool GetCustomInputCoordinateSystem(FMatrix& OutMatrix, void* InData) override;

	void SetSequencer(const TSharedPtr<ISequencer>& InSequencer);
	void SetTrailHierarchy(const TSharedPtr<UE::Sequencer::FAnimMixerTrailHierarchy>& InHierarchy) { WeakTrailHierarchy = InHierarchy; }
	void InvalidateAllCachedPoses();

public:
	// Key the Location and/or Rotation channels on the decoration at a specific frame time, only the axes in
	// LocationAxes and RotationAxes (one bit each: X, Y, Z, and Roll, Pitch, Yaw).
	// Static so it can be called from trail key editing as well.
	static void KeyOffsetChannels(
		UMovieSceneRootMotionSettingsDecoration* Decoration,
		const FVector& LocationOffset,
		const FRotator& RotationOffset,
		FFrameNumber KeyTime,
		const bool bShouldAutoKey,
		const bool bKeyLocation = true,
		const bool bKeyRotation = true,
		const uint8 LocationAxes = 0b111,
		const uint8 RotationAxes = 0b111);

	// The edit KeyOffsetChannels makes to one channel: edit the key at KeyTime, add one when auto-keying a keyed
	// channel, or set the default. A drag moves an added key without re-tangenting, so the curve stays linear in its
	// value; with bRetangent the channel's auto tangents are recomputed after the edit.
	static void SetOffsetKey(FMovieSceneDoubleChannel& Channel, FFrameNumber KeyTime, double Value, bool bShouldAutoKey, bool bRetangent = false);

	// The section evaluated on its own at Frame. Identity when the section cannot be evaluated.
	static UE::Sequencer::FOffsetDragFrame EvaluateDragFrame(const TSharedPtr<ISequencer>& Sequencer, UMovieSceneSection* Section, FFrameNumber Frame);

	// One gizmo or trail key step on a section's offset at KeyTime: turn it by WorldRot, then move the root by
	// WorldDrag. Each part keys only its own channels.
	static void ApplyOffsetDragStep(
		const TSharedPtr<ISequencer>& Sequencer,
		UMovieSceneSection* Section,
		UMovieSceneRootMotionSettingsDecoration* Decoration,
		FFrameNumber KeyTime,
		UE::Sequencer::FOffsetDragState& DragState,
		const FVector& WorldDrag,
		const FRotator& WorldRot,
		bool bShouldAutoKey);

	// When a drag ends: recompute the auto tangents of the channels it keyed at KeyTime, which the drag left as they
	// were when it added the key, then move the location keys so the root is back where the drag left it. Tangents
	// are not linear in the key values, so that takes a few Newton steps. Keys follow the drag's bShouldAutoKey, so
	// without auto-key an axis keyed elsewhere but not at KeyTime cannot help. DroppedRoot is where the drag left the
	// root, when settling another section first could already have moved it; otherwise it is read here.
	static void SettleOffsetKeys(
		const TSharedPtr<ISequencer>& Sequencer,
		UMovieSceneSection* Section,
		UMovieSceneRootMotionSettingsDecoration* Decoration,
		FFrameNumber KeyTime,
		bool bShouldAutoKey,
		TOptional<FVector> DroppedRoot = {});

	// The gizmo drag on the selected roots, without the viewport: InputDelta, StartTracking and EndTracking call
	// these. Each selected section keeps its own drag state.
	bool BeginDragInternal();
	void ApplyRootDrag(const FVector& WorldDrag, const FRotator& WorldRot);
	bool EndDragInternal();

	// Respond to sequencer section selection changes by auto-selecting roots
	// for sections that have a root motion settings decoration
	void OnSequencerSectionSelectionChanged(TArray<UMovieSceneSection*> SelectedSections);

private:
	// The selected roots being dragged, earliest section first, since a section can be anchored where an earlier one ends.
	TArray<UE::Sequencer::FMixerSelectedRootData> GetDraggedRootsInTimeOrder() const;

	bool IsSomethingSelected() const;
	bool IsTrailKeySelected() const;
	void InvalidateOffsetCacheForSelection();

	void OnMovieSceneDataChanged(EMovieSceneDataChangeType DataChangeType);
	void OnEditorModeIDChanged(const FEditorModeID& ModeID, bool bIsEnteringMode);

	// Moves this mode to the end of the active mode list so its widget-location
	// query is selected first by FEditorModeTools::GetWidgetLocation.
	void EnsureWidgetPriority();

	// Find the skeletal mesh component bound to a section's track in the sequencer
	USkeletalMeshComponent* FindSkelMeshForSection(UMovieSceneSection* Section) const;

public:
	// Cached skeleton pose for a single section, invalidated when scrub time or data changes.
	// Public alongside GetOrEvaluateSectionPose below so tests can drive the pose evaluation
	// directly; Render is the only production caller and needs a live scene view.
	struct FCachedSectionPose
	{
		FFrameNumber CachedAtFrame;
		FTransform RootMotionTransform = FTransform::Identity;
		UE::UAF::FLODPoseHeap Pose;
		UE::UAF::FDataHandle RefPoseHandle;
		TArray<FTransform> WorldBoneTransforms;
		TArray<int32> ParentBoneIndices;
		FVector RootBoneLocation = FVector::ZeroVector;
		FTransform RenderedRootTransform = FTransform::Identity;
		bool bComponentSpaceRoot = false;
	};

	// Evaluate or retrieve the cached skeleton pose for a section
	FCachedSectionPose& GetOrEvaluateSectionPose(
		UMovieSceneSection* Section,
		UMovieSceneAnimationMixerTrack* MixerTrack,
		USkeletalMeshComponent* SkelMeshComp,
		FFrameNumber CurrentFrame);

private:
	TWeakPtr<ISequencer> WeakSequencer;
	TWeakPtr<UE::Sequencer::FAnimMixerTrailHierarchy> WeakTrailHierarchy;
	TArray<UE::Sequencer::FMixerSelectedRootData> SelectedRootData;
	FTransform CurrentRootTransform;

	// Per selected section, keyed by section object
	TMap<FObjectKey, UE::Sequencer::FOffsetDragState> DragStates;

	// Per-section cached skeleton poses, keyed by section object
	TMap<FObjectKey, FCachedSectionPose> CachedSectionPoses;

	// Last frame we rendered at, used to detect scrub position changes
	FFrameNumber LastRenderedFrame = FFrameNumber(TNumericLimits<int32>::Min());

	bool bIsTransacting = false;
	bool bManipulatorMadeChange = false;
	bool bReorderingSelf = false;

	FDelegateHandle SectionSelectionChangedHandle;
	FDelegateHandle MovieSceneDataChangedHandle;
	FDelegateHandle EditorModeIDChangedHandle;
};
