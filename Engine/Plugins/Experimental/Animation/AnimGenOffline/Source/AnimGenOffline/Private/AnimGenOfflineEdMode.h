// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimGenOfflineControlRigListener.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineFootContactDrawing.h"
#include "AnimGenOfflineTargetPoseDrawing.h"
#include "EdMode.h"
#include "EditorModeManager.h"
#include "EventHandlers/ISequenceDataEventHandler.h"
#include "EventHandlers/ISignedObjectEventHandler.h"
#include "EventHandlers/MovieSceneDataEventContainer.h"
#include "Templates/UniquePtr.h"
#include "UObject/WeakObjectPtr.h"

class AActor;
class FPrimitiveDrawInterface;
class FSceneView;
struct FMovieSceneChannelMetaData;
class FTransactionObjectEvent;
class FViewport;
class ISequencer;
class UAnimGenOfflineGeneratorSection;
class UAnimGenOfflinePoseGeneratorEditor;
class UMovieScene;
class UMovieSceneSection;
enum class EMovieSceneDataChangeType;

namespace UE::AnimGenOffline
{
	// Hidden, non-displacing editor mode that renders the debug visuals of the tracked sequencers' generator
	// sections, all or selected only (see Draw All Sections). IsCompatibleWith is true so it stacks with other
	// modes, and the transform widget only shows while a target-transform marker is selected.
	class FAnimGenOfflineGeneratorEdMode final : public FEdMode, public UE::MovieScene::ISignedObjectEventHandler,
		public UE::MovieScene::ISequenceDataEventHandler
	{
	public:
		static const FEditorModeID EM_AnimGenOfflineGenerator;

		FAnimGenOfflineGeneratorEdMode();
		void DiscardAutoGenerateForSection(const UAnimGenOfflineGeneratorSection* Section);

		// The global OnObjectTransacted binding, the per-sequencer lambdas, and the MovieScene signed-object
		// links all hold raw this, so they must be unbound here while sequencers are still tracked.
		virtual ~FAnimGenOfflineGeneratorEdMode() override;

		//~ Begin FEdMode overrides.
		virtual bool IsCompatibleWith(FEditorModeID OtherModeID) const override
		{
			return true;
		}

		// Binds the mode-change event that keeps our widget queries ahead of later-activated modes, and
		// tears the interaction state down again so no dangling transaction or selection survives the mode.
		virtual void Enter() override;
		virtual void Exit() override;

		virtual bool UsesTransformWidget() const override;
		virtual bool UsesTransformWidget(UE::Widget::EWidgetMode CheckMode) const override;
		virtual bool ShouldDrawWidget() const override;
		virtual FVector GetWidgetLocation() const override;
		virtual bool GetCustomDrawingCoordinateSystem(FMatrix& InMatrix, void* InData) override;
		virtual bool GetCustomInputCoordinateSystem(FMatrix& InMatrix, void* InData) override;
		virtual EAxisList::Type GetWidgetAxisToDraw(UE::Widget::EWidgetMode InWidgetMode) const override;

		virtual bool HandleClick(FEditorViewportClient* InViewportClient, HHitProxy* HitProxy, const FViewportClick& Click) override;
		virtual bool InputDelta(FEditorViewportClient* InViewportClient, FViewport* InViewport, FVector& InDrag, FRotator& InRot, FVector& InScale) override;

		// The legacy widget drives StartTracking/EndTracking while the ITF gizmo drives BeginTransform/
		// EndTransform, so both pairs delegate to the shared marker-drag helpers.
		virtual bool StartTracking(FEditorViewportClient* InViewportClient, FViewport* InViewport) override;
		virtual bool EndTracking(FEditorViewportClient* InViewportClient, FViewport* InViewport) override;
		virtual bool BeginTransform(const FGizmoState& InState) override;
		virtual bool EndTransform(const FGizmoState& InState) override;

		// Returning false keeps the new ITF gizmos and viewport controls enabled while this mode is
		// active, the widget overrides above are all the ITF gizmo needs.
		virtual bool RequiresLegacyViewportInteractions() const override
		{
			return false;
		}

		virtual void Render(const FSceneView* View, FViewport* Viewport, FPrimitiveDrawInterface* PDI) override;

		// Drives the debounced auto-generate independent of viewport drawing, so edits fire a regenerate
		// even when no section is selected.
		virtual void Tick(FEditorViewportClient* ViewportClient, float DeltaTime) override;
		//~ End FEdMode overrides.

		// Track a Sequencer instance so its section-selection events drive which section we draw.
		void AddSequencer(TWeakPtr<ISequencer> InSequencer);

		// Stop tracking a Sequencer instance and unbind its selection delegate.
		void RemoveSequencer(TWeakPtr<ISequencer> InSequencer);

		// True while we resample target poses. The Control Rig pose listener uses this to ignore the rig
		// evaluations our own timeline scrubbing triggers.
		bool IsSamplingTargetPose() const
		{
			return bSamplingTargetPose;
		}

		// True while the pose edit state snaps the rig onto a stored target pose. The Control Rig pose
		// listener uses this to ignore the rig evaluations the snap and its playhead scrub trigger.
		bool IsApplyingPoseSnap() const
		{
			return bApplyingPoseSnap;
		}

		// Dirties the target-pose preview so the next Tick reconciles. Called by the Control Rig pose
		// listener after it adds or flags a target-pose key.
		void MarkTargetPosePreviewDirty()
		{
			bTargetPoseDirty = true;
		}

		// Runs the target pose reconcile a drag held back or dirtied after its last pass right away, so the final drag pose
		// is captured inside the drag's transaction. Called by the Control Rig pose listener when a transaction finalizes.
		void FlushDeferredTargetPoses()
		{
			if (bReconcileDeferred || (bTargetPoseDirty && bReconciledInTransaction))
			{
				ReconcilePendingTargetPoses(/*bForce*/ true);
			}
			bReconciledInTransaction = false;
		}

	private:
		// A spline binding that Sequencer removed, with the placements collected for the actors that were attached to it.
		struct FRemovedSpline
		{
			FGuid Binding;
			TArray<FAnimGenOfflineEditorHelpers::FDetachedSplinePlacement> Placements;
		};

		struct FSequencerEntry
		{
			TWeakPtr<ISequencer> Sequencer;
			FDelegateHandle SelectionChangedHandle;
			FDelegateHandle MovieSceneChangedHandle;
			FDelegateHandle ChannelChangedHandle;
			FDelegateHandle ActivateSequenceHandle;

			// Undo/redo listener link on the focused MovieScene. Heap allocated because the node is an
			// intrusive list element whose address must stay stable, and entries live in a TArray.
			TUniquePtr<UE::MovieScene::TNonIntrusiveEventHandler<UE::MovieScene::ISignedObjectEventHandler>> SignedObjectHandlerLink;
			TWeakObjectPtr<UMovieScene> LinkedMovieScene;

			// Structure listener link on the same MovieScene, which reports a binding that Sequencer removes on its own.
			TUniquePtr<UE::MovieScene::TNonIntrusiveEventHandler<UE::MovieScene::ISequenceDataEventHandler>> SequenceDataHandlerLink;

			// Spline bindings that were removed outside the plugin's own delete, with the placements of the actors that
			// were on them. They wait here until the removal is complete and are applied on the next data change or tick.
			TArray<FRemovedSpline> RemovedSplines;

			// Where each attached spline rail stands when its attachment starts, read while the rail tracks exist.
			// A removed binding takes its tracks along, so this is all that is left to place its rail afterward.
			TArray<FAnimGenOfflineEditorHelpers::FSplineAttachStart> SplineAttachStarts;
		};

		// Reads the entry's spline attach starts again from its linked MovieScene, or drops them without one.
		void RefreshSplineAttachStarts(FSequencerEntry& Entry) const;

		// Drops the entry's MovieScene undo/redo listener unconditionally, then removes the delegates the
		// entry bound on its sequencer (selection, MovieScene, channel, activation) if it is still alive.
		void UnbindSequencerEntry(FSequencerEntry& Entry) const;

		// One generator section Render draws this frame, paired with the sequencer that owns it so the draw
		// helpers can resolve its bound actor. Weak because a stored TSharedPtr would trip FSequencer's ensure.
		struct FSectionDrawEntry
		{
			UAnimGenOfflineGeneratorSection* Section = nullptr;
			TWeakPtr<ISequencer> Sequencer;
		};

		// Rebuilds SectionDrawList for this frame: every generator section when Draw All Sections is on,
		// otherwise the selection-implied sections plus those carrying an active viewport marker or pose
		// edit. A no-op when the list was already built this frame by another viewport's Render.
		void BuildSectionDrawList();

		// The tracked sequencer whose focused MovieScene owns the section, or an empty pointer. Viewport
		// interactions on sections drawn without being selected resolve their sequencer through this.
		TWeakPtr<ISequencer> FindSequencerForSection(const UAnimGenOfflineGeneratorSection* Section) const;

		// Recomputes the active section from the sequencer's full selection state (sections, keys, channels).
		// Called on every OnChanged broadcast so the section stays active when the user drills into its channels.
		void OnSequencerSelectionChanged(TWeakPtr<ISequencer> InSequencer);

		// Resolves the selected keys on the target channels into the viewport marker selection and the pose
		// edit state. Runs before the section early-out so key selection changes within one section are seen too.
		void ResolveSelectedTargetKeys(ISequencer& Sequencer, TWeakPtr<ISequencer> InSequencer);

		// The stored keyframe of the selected target-transform marker, or nullptr when the selection is
		// empty or its key tick no longer resolves to a stored keyframe (key deleted, undo, reconcile).
		const FAnimGenOfflineTargetTransformKeyframe* ResolveSelectedTransformKeyframe() const;

		// Selects the target-transform marker identified by its stable key tick and moves this mode to
		// the front of the widget arbitration so the gizmo appears at the marker.
		void SelectTransformMarker(UAnimGenOfflineGeneratorSection* Section, FFrameNumber KeyTick, bool bFromTimeline);
		void ClearTransformMarkerSelection();

		// Shared marker-drag bracket for the legacy widget and the ITF gizmo. The transaction opens
		// lazily on the first non-zero delta in InputDelta and closes here at drag end.
		bool BeginMarkerDrag();
		bool EndMarkerDrag(FEditorViewportClient* InViewportClient);

		// Moves this mode to the end of the active mode list so its widget-location query is selected
		// first by FEditorModeTools::GetWidgetLocation, ahead of the Control Rig edit mode.
		void EnsureWidgetPriority();

		// Enters the pose edit state for the target-pose key carrying KeyTick: jumps the playhead to the key's
		// grid frame. Only legacy layered rigs snap to the stored pose, with bForceResnap allowing a repeated snap.
		void EnterTargetPoseEditState(UAnimGenOfflineGeneratorSection* Section, FFrameNumber KeyTick,
		                              TWeakPtr<ISequencer> InSequencer, bool bForceResnap, bool bFromTimelineSelection);

		// Ends pose-edit bookkeeping without changing rig keys. Generation clears legacy layered deltas
		// while preserving managed authoring keys.
		void ExitTargetPoseEditState();

		// Marks the target poses dirty so the next Render resamples, unless we are mid-sample ourselves.
		// Bound to each tracked sequencer's OnMovieSceneDataChanged so edits drive the live preview.
		void OnMovieSceneDataChanged(TWeakPtr<ISequencer> InSequencer);

		// Bound to FCoreUObjectDelegates::OnObjectTransacted. Drives edit-triggered auto-generate: edits
		// owned by a generator section regenerate just that section, other MovieScene edits and edits to
		// actors bound in a sequence (moves, spline changes) regenerate that sequencer's sections.
		void OnObjectTransacted(UObject* Object, const FTransactionObjectEvent& Event);

		// Runs once after every undo and redo. An undo that removes a spline actor leaves its character attached to the dead
		// mount, because Sequencer attaches outside of the undo buffer, so the tracked sequencers free such characters here.
		void OnPostUndoRedo();

		// Removes the object transacted and post undo redo bindings. Does nothing for a binding that is not there.
		void UnbindTransactionDelegates();

		// Bound to each tracked sequencer's OnChannelChangedWithTime. Curve Editor edits commit through a
		// custom undo change without calling Modify() on the section, so OnObjectTransacted never sees
		// them. This is the commit notification that does fire, once per edited section at drag end.
		void OnSequencerChannelChanged(TWeakPtr<ISequencer> InSequencer,
		                               const TArray<FFrameNumber>& Frames,
		                               const FMovieSceneChannelMetaData* MetaData,
		                               UMovieSceneSection* Section);

		// Bound to each tracked sequencer's OnActivateSequence, so the undo/redo listener follows the
		// focused MovieScene when the user drills into or out of a subsequence.
		void OnSequencerActivatedSequence(TWeakPtr<ISequencer> InSequencer);

		// Relinks the entry's undo/redo listener to its sequencer's focused MovieScene, or unlinks it
		// when the sequencer no longer resolves one. No-op when already linked to that MovieScene.
		void LinkSignedObjectHandler(FSequencerEntry& Entry);

		//~ Begin UE::MovieScene::ISignedObjectEventHandler
		// Fires for any signed object changing under a linked MovieScene. Only undo/redo is handled here:
		// a Curve Editor undo restores channel data through a custom change that never reaches
		// OnObjectTransacted, but its PostEditUndo still flushes through this with the edited section.
		virtual void OnModifiedIndirectly(UMovieSceneSignedObject* Origin) override;
		//~ End UE::MovieScene::ISignedObjectEventHandler

		//~ Begin UE::MovieScene::ISequenceDataEventHandler
		// Fires when a linked MovieScene loses a binding. A spline rail that goes this way still has its actor, so the
		// placements of the actors attached to it are collected here and applied once the removal is complete.
		virtual void OnBindingRemoved(const FGuid& ObjectBindingID) override;
		//~ End UE::MovieScene::ISequenceDataEventHandler

		// Gives the actors of the entry's removed splines their placements and drops the dangling attach sections.
		// Returns whether anything was applied. Inside an open transaction the edit joins it, so one undo restores the spline.
		bool ApplyRemovedSplinePlacements(FSequencerEntry& Entry);

		// Dirties the live target-pose preview and the pending retarget check for an observed edit,
		// guarded so notifications fired by our own sampling pass cannot re-arm the preview in a loop.
		void MarkPreviewDirtyForEdit();

		// Reconciles the target poses and transforms of every generator section in the tracked sequencers
		// when the preview is dirty. Runs from Tick so a key added while its section is not selected, such
		// as the channel row's add-key button, still pins the rig pose instead of waiting for a selection.
		// While a transaction is open, such as a gizmo drag, it runs at most every DragReconcileIntervalSeconds
		// unless bForce is set, and FlushDeferredTargetPoses catches up when the transaction finalizes.
		void ReconcilePendingTargetPoses(bool bForce = false);

		// Shared classification for edit notifications that carry the edited object. Dirties the live
		// preview, then arms the auto-generate for the sections the edit affects.
		void ClassifyAndArmForSequencerObject(UObject& Object);

		// Arm a pose-only regenerate of just the owning section. Edits owned by a generator section
		// (prompts, constraint keys, ranges) never move the actor, so trajectory stays clean.
		void ArmForGeneratorSectionEdit(UAnimGenOfflineGeneratorSection& OwningSection);

		// Arm regenerates for an edited object whose outer is the MovieScene (transform tracks, attach
		// tracks, track edits). Maps the edit to its object binding so only the character it drives
		// regenerates; edits that resolve to no binding regenerate every section in the sequencer.
		void ArmForMovieSceneObjectEdit(UObject& Object, UMovieScene& MovieScene);

		// False while sampling target poses or applying a generated result, so those self-inflicted
		// notifications cannot arm the auto-generate and regenerate in a loop.
		bool CanArmAutoGenerate() const;

		// Re-checks every tracked sequencer's sections against the character mesh bound to them and redoes
		// the retarget where it was swapped. Runs from Tick, so the re-bake lands after the user's transaction.
		void RefreshSectionsForStaleRetargets();

		// Arm the debounced auto-generate for the section, when it is auto-enabled and its generator
		// supports background generation. Pose-only edits pass bTrajectoryDirty false so the resulting
		// regenerate may reuse cached whole-section trajectory samples.
		void MarkSectionDirty(UAnimGenOfflineGeneratorSection* Section, TWeakPtr<ISequencer> InSequencer,
		                      bool bTrajectoryDirty);

		// Arm the debounced auto-generate for the sections the edited binding drives: sections on the
		// binding itself, plus sections of characters attached to it (the trajectory spline rail).
		void MarkSectionsDirtyForBinding(TWeakPtr<ISequencer> InSequencer,
		                                 UMovieScene& MovieScene,
		                                 const FGuid& EditedBinding,
		                                 bool bTrajectoryDirty);

		// Arm the debounced auto-generate for every auto-enabled async generator section in the sequencer.
		// For edits that cannot be mapped to a single section, like trajectory or attach track changes.
		void MarkSectionsDirtyForSequencer(TWeakPtr<ISequencer> InSequencer);

		// Push an active-section notification to NewEditor and clear any previously notified editor that is
		// no longer selected. Keeps per-editor live-preview state consistent across selection churn.
		void NotifyActiveSectionChanged(UAnimGenOfflinePoseGeneratorEditor* NewEditor,
		                                UAnimGenOfflineGeneratorSection* NewSection,
		                                TWeakPtr<ISequencer> InSequencer);

		TArray<FSequencerEntry> SequencerEntries;
		TWeakObjectPtr<UAnimGenOfflineGeneratorSection> SelectedSection;

		// The sequencer that owns SelectedSection. Render uses this to re-notify a newly created editor when
		// the section's Instanced pose generator is replaced (details-panel re-instancing) without a reselection.
		TWeakPtr<ISequencer> SelectedSequencer;

		// The pose-generator editor we most recently called OnActiveSectionChanged on with a non-null section.
		// Tracked so we can clear it when selection moves to a different generator type or no section.
		TWeakObjectPtr<UAnimGenOfflinePoseGeneratorEditor> NotifiedPoseGeneratorEditor;

		// The sections Render draws this frame with their owning sequencers. Rebuilt once per frame and
		// shared by the frame's remaining viewports. Never read the stale entries.
		TArray<FSectionDrawEntry> SectionDrawList;
		TArray<UAnimGenOfflineGeneratorSection*> SectionDrawScratch;

		// The engine frame SectionDrawList was last built on. Starts at a value GFrameCounter never
		// reaches, so the very first Render always builds.
		uint64 SectionDrawListFrame = TNumericLimits<uint64>::Max();

		// Reusable scratch buffers for foot-contact drawing, kept here so Render does not reallocate them
		// every frame. Holds no per-section state, so all drawn sections share it.
		FFootContactDrawScratch FootContactDrawScratch;

		// Reusable scratch buffers for target-pose drawing, one per drawn section because the scratch
		// caches skeleton topology per mesh and sections of different characters would thrash one cache.
		TMap<TWeakObjectPtr<const UAnimGenOfflineGeneratorSection>, FTargetPoseDrawScratch> TargetPoseDrawScratchPerSection;

		// Caches and buffers for the retarget debugging overlay, per section for the same reason. Each
		// entry holds a reverse-retargeted copy of its section's captured poses that survives between frames.
		TMap<TWeakObjectPtr<const UAnimGenOfflineGeneratorSection>, FRetargetDebugDrawScratch> RetargetDebugDrawScratchPerSection;

		// The target pose data serial of its section each retarget overlay was last checked against.
		TMap<TWeakObjectPtr<const UAnimGenOfflineGeneratorSection>, uint32> RetargetDebugPoseDataSerialPerSection;

		// True when a MovieScene change has been reported and the target poses have not yet resampled.
		bool bTargetPoseDirty = false;

		// Every mouse move of a drag dirties the preview and a live capture evaluates the whole sequence, so while a
		// transaction is open the reconcile runs at this interval instead of every frame.
		static constexpr double DragReconcileIntervalSeconds = 0.1;
		double LastReconcileSeconds = 0.0;

		// True when the interval held a dirty reconcile back. The transaction finalize then runs it.
		bool bReconcileDeferred = false;

		// True when a reconcile ran while a transaction was open, which marks an interactive edit such as a drag whose
		// final pose the transaction finalize has to capture.
		bool bReconciledInTransaction = false;

		// True when an edit can have moved the bound actor, so the next reconcile must resample the
		// per-key actor transforms. Pose-only Control Rig edits leave this false to reuse stored ones.
		bool bTargetActorTransformsDirty = true;

		// True while we resample target poses, so the OnMovieSceneDataChanged notifications fired by our
		// own track muting do not re-arm the dirty flag in a loop.
		bool bSamplingTargetPose = false;

		// The target-transform marker selected in the viewport or through a timeline key, identified by
		// its stable key tick. The transform widget shows while this resolves to a stored keyframe.
		TWeakObjectPtr<UAnimGenOfflineGeneratorSection> SelectedTransformSection;
		TOptional<FFrameNumber> SelectedTransformKeyTick;

		// True when the marker selection came from a timeline key, so deselecting the key clears it while
		// a viewport-click selection persists until the user clicks elsewhere.
		bool bTransformSelectionFromTimeline = false;

		// Marker drag state shared by the legacy widget and the ITF gizmo paths.
		bool bTrackingMarkerDrag = false;
		bool bMarkerDragMadeChange = false;

		// The target-pose key currently being edited. KeyTick is the selected channel key, MergedKeyTick
		// the shared keyframe identity across the section's target channels, GridTick its grid frame.
		struct FTargetPoseEditState
		{
			TWeakObjectPtr<UAnimGenOfflineGeneratorSection> Section;
			FFrameNumber KeyTick;
			FFrameNumber MergedKeyTick;
			FFrameNumber GridTick;
			bool bActive = false;

			// True when the edit came from a timeline key selection, so deselecting that key exits it while
			// a viewport ghost-click edit persists across selection changes until another exit path ends it.
			bool bFromTimelineSelection = false;
		};
		FTargetPoseEditState PoseEditState;

		// True while the pose edit state snaps the rig onto a stored pose, see IsApplyingPoseSnap().
		bool bApplyingPoseSnap = false;

		// Guards EnsureWidgetPriority against reacting to the mode change events it raises itself.
		bool bReorderingSelf = false;

		// Bound to the mode manager's OnEditorModeIDChanged while this mode is entered.
		FDelegateHandle ModeChangedHandle;

		// True when an edit that can have made a section's retarget stale was reported and the sections have
		// not been re-checked since. Starts true, so a sequence saved after a swap is validated on open.
		bool bRetargetCheckPending = true;

		// Edit-driven auto-generate. Sections whose inputs changed are queued here with a timestamp, and
		// Tick fires a background regenerate for each once edits settle.
		struct FAutoGenerateDirtyEntry
		{
			TWeakObjectPtr<UAnimGenOfflineGeneratorSection> Section;
			TWeakPtr<ISequencer> Sequencer;

			// True when any of the coalesced edits can have changed the actor trajectory. Forwarded to
			// the regenerate request so pose-only edits may reuse cached trajectory samples.
			bool bTrajectoryDirty = true;
		};

		TArray<FAutoGenerateDirtyEntry> AutoGenerateDirty;
		double AutoGenerateDirtyTime = 0.0;

		// Debounce window before an edit triggers a regenerate, so rapid edits coalesce into one job.
		static constexpr double AutoGenerateDebounceSeconds = 0.35;

		// Handle for the FCoreUObjectDelegates::OnObjectTransacted binding, bound while any sequencer is tracked.
		FDelegateHandle ObjectTransactedHandle;

		// Handle for the FEditorDelegates::PostUndoRedo binding, bound while any sequencer is tracked.
		FDelegateHandle PostUndoRedoHandle;

		// Turns control edits on authoring Control Rigs into target-pose keys, and diffs the rig tracks so keys created
		// there pair too and moved ones relocate theirs. Subscriptions refresh on registration and scene changes.
		FAnimGenOfflineControlRigPoseListener ControlRigPoseListener;
	};
} // namespace UE::AnimGenOffline
