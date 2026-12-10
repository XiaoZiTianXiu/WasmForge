// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Map.h"
#include "Delegates/IDelegateInstance.h"
#include "Misc/FrameNumber.h"
#include "Misc/Guid.h"
#include "Rigs/RigHierarchyDefines.h"
#include "UObject/Object.h"
#include "UObject/WeakObjectPtr.h"

class ISequencer;
class UControlRig;
class UMovieScene3DTransformSection;
class UMovieSceneControlRigParameterSection;
class UTimePosingData;
enum class EMovieSceneDataChangeType;
struct FRigControlElement;
struct FRigControlModifiedContext;

namespace UE::AIE::TimePosing
{
	class FTimePosingSequencerExtension;

	/**
	 * Plain C++ struct held by value on FTimePosingSequencerExtension. Drives the
	 * edit -> weighted-key-delta machinery for a single Sequencer, reacting to any tool that
	 * commits a value at the playhead (gizmo, AnimDetails, pivot, motion trail, details panel).
	 *
	 * Lifecycle is driven directly by FTimePosingSequencerExtension::SetActive:
	 *  - SetActive(true) calls Start(this) -> binds ControlModified across the focused Control Rigs
	 *    and subscribes to the Sequencer's data/time-changed delegates.
	 *  - SetActive(false) calls Stop() -> unbinds everything.
	 *  - Extension destructor calls Stop() so any still-bound delegates are cleaned up.
	 *
	 * Multi-Sequencer: each extension has its own struct binding independently to its own rigs.
	 * When a broadcast fires, FindSectionToKey returns null when the edited rig/section isn't in
	 * this Sequencer's movie scene, so foreign extensions short-circuit with no work.
	 */
	struct FTimePosingViewportInteractor
	{
		FTimePosingViewportInteractor() = default;
		~FTimePosingViewportInteractor();

		// Held by value on the extension and identity matters (bound delegates capture `this`),
		// so disable copy/move.
		FTimePosingViewportInteractor(const FTimePosingViewportInteractor&) = delete;
		FTimePosingViewportInteractor& operator=(const FTimePosingViewportInteractor&) = delete;
		FTimePosingViewportInteractor(FTimePosingViewportInteractor&&) = delete;
		FTimePosingViewportInteractor& operator=(FTimePosingViewportInteractor&&) = delete;

		/** Bind ControlModified + the Sequencer data/time delegates. Idempotent: subsequent calls before Stop() no-op. */
		void Start(FTimePosingSequencerExtension* InOwningExtension);

		/** Unbind all delegates. Idempotent: safe if Start was never called. */
		void Stop();

		/** @return true if currently bound (between Start and Stop). */
		bool IsBound() const { return bBound; }

		/**
		 * Open an off-frame edit (see FTimePosingOffFrameEditScope). Pauses live spreading and, when
		 * InEditFrames holds exactly one distinct frame, snapshots every tracked section there. Nests.
		 * @return true when the outermost call took a snapshot (a spread can follow).
		 */
		bool BeginOffFrameEdit(TConstArrayView<FFrameNumber> InEditFrames);

		/**
		 * Close BeginOffFrameEdit opened in InGeneration (ignored if Stop ran since). The outermost close spreads
		 * the committed key deltas at the snapshot frame when bInSpread.
		 */
		void EndOffFrameEdit(uint32 InGeneration, bool bInSpread = true);

		/** @return the off-frame edit generation; Stop() advances it so scopes opened before it can't close later ones. */
		uint32 GetOffFrameEditGeneration() const { return OffFrameEditGeneration; }

	private:
		/**
		 * Bound to ISequencer::OnMovieSceneDataChanged. Rebinds ControlModified (tracks may have come or
		 * gone) and runs DetectTransformEdits to catch tool-agnostic transform key commits. Then, for each
		 * pending snapshot whose section signature advanced, applies the stored delta if the pose key is now
		 * present at the current frame, or discards it if the section changed for some other reason (the "no
		 * unrelated change" guard). Ignored while bApplyingPending is set (re-entrancy).
		 */
		void OnMovieSceneDataChanged(EMovieSceneDataChangeType InChangeType);

		/** Bound to ISequencer::OnGlobalTimeChanged - discards any pending pose (the playhead moved). */
		void OnSequencerTimeChanged();

		/** Drop any armed/pending snapshots without applying them. */
		void InvalidatePending();

		/**
		 * Bound to UControlRig::ControlModified for every tracked Control Rig. Fires when a user changes a
		 * control value via the gizmo, AnimDetails, pose-paste, the pivot tool, a manual key, etc. - all of
		 * which route through SetControlValue at the current time. Mirrors
		 * FControlRigParameterTrackEditor::HandleControlModified: gated to SetKey != Never (a user keying
		 * edit, not evaluation / curve-editor sync) plus the ProxyControl/VisualCue and game-thread guards.
		 * Diffs the committed key on the control's section-to-key against the pre-edit SectionBaselines
		 * snapshot, deferring until the pose key is committed (see OnMovieSceneDataChanged).
		 */
		void OnControlModified(UControlRig* InControlRig, FRigControlElement* InControlElement, const FRigControlModifiedContext& InContext);

		/**
		 * (Re)bind ControlModified across the Control Rigs in the focused movie scene: binds rigs not yet
		 * bound and unbinds ones that have gone away. Called on Start and whenever the movie scene data
		 * changes (a track/rig may have been added or removed).
		 */
		void RebindControlRigs();

		/** Unbind ControlModified from every rig in BoundControlRigs and clear it. */
		void UnbindControlRigs();

		/**
		 * Snapshot the pre-edit reference values evaluated at the current playhead, for both object types:
		 *  - every tracked CR section's float channel values into SectionBaselines (what
		 *    ComputeCommittedControlDeltas diffs the committed key against), and
		 *  - every transform section's 9 double channel values into TransformSectionBaselines (what
		 *    DetectTransformEdits diffs the committed key against).
		 * Captured here (Start, and on every playhead move) because by the time the edit is observed the
		 * new key may already be written onto the channel, so the channel itself no longer holds the
		 * pre-edit value.
		 */
		void RefreshBaselines();

		/**
		 * The tool-agnostic counterpart to OnControlModified. Called from OnMovieSceneDataChanged. Transforms
		 * have no live-value delegate, so for each tracked transform section whose signature has advanced (i.e.
		 * some tool - gizmo, pivot, motion trail, details panel - committed a key), diffs the committed key at
		 * the baseline frame against TransformSectionBaselines and spreads the falloff (ApplyActorPose), then
		 * re-baselines the section so a multi-fire edit (spinner drag / continuous autokey) accumulates the
		 * delta exactly once. Guarded by bApplyingPending.
		 */
		void DetectTransformEdits();

		/** @return the section InControlName keys into on InRig's track (per-control anim layer routing, else the track's section-to-key). */
		UMovieSceneControlRigParameterSection* FindSectionToKey(const TSharedRef<ISequencer>& InSequencer, UControlRig* InRig, const FName& InControlName) const;

		/** Per-control snapshot of the float channel values captured pre-edit (from SectionBaselines). */
		struct FControlSnapshot
		{
			TWeakObjectPtr<UMovieSceneControlRigParameterSection> WeakSection;
			int32 FirstChannelIndex = INDEX_NONE;
			int32 ChannelCount = 0;
			FFrameNumber FrameAtStart;
			TArray<float> PreDragValues;

			/** Full (weight-1) delta per channel; 0 for channels that didn't move. */
			TArray<double> FullDeltas;

			/** Per-channel live-value moved flags; empty means every channel is eligible. */
			TArray<bool> MovedChannels;

			/** Pre-edit section signature; used to detect when the pose key gets committed. */
			FGuid SectionSignature;
		};

		/**
		 * Fill InOutSnapshot.FullDeltas from the committed key at FrameAtStart minus PreDragValues, per channel.
		 * @return true if any channel has a committed key that moved.
		 */
		bool ComputeCommittedControlDeltas(FControlSnapshot& InOutSnapshot, const UTimePosingData& InData) const;

		struct FRigControlKey
		{
			TWeakObjectPtr<UControlRig> WeakRig;
			FName ControlName;

			friend uint32 GetTypeHash(const FRigControlKey& InKey)
			{
				return HashCombine(GetTypeHash(InKey.WeakRig), GetTypeHash(InKey.ControlName));
			}
			bool operator==(const FRigControlKey& InOther) const
			{
				return WeakRig == InOther.WeakRig && ControlName == InOther.ControlName;
			}
		};

		/**
		 * Snapshot of the 9 transform-section double channel values, captured pre-edit. The channel order
		 * matches UMovieScene3DTransformSection::CacheChannelProxy:
		 * 0..2 Location.X/Y/Z, 3..5 Rotation.X/Y/Z (Roll/Pitch/Yaw), 6..8 Scale.X/Y/Z.
		 */
		struct FActorSnapshot
		{
			TWeakObjectPtr<UMovieScene3DTransformSection> WeakSection;
			FFrameNumber FrameAtStart;
			double PreDragValues[9] = { 0,0,0, 0,0,0, 1,1,1 };

			/** Full (weight-1) delta per channel; 0 for channels that didn't move. */
			double FullDeltas[9] = {};

			/** Pre-edit section signature; used to detect when the pose key gets committed. */
			FGuid SectionSignature;
		};

		/**
		 * Fill InOutSnapshot.FullDeltas from the committed key at FrameAtStart minus PreDragValues, per channel.
		 * @return true if any channel has a committed key that moved.
		 */
		bool ComputeCommittedActorDeltas(FActorSnapshot& InOutSnapshot, const UTimePosingData& InData) const;

		/** Call the matching callable for every CR / transform section in the focused movie scene. */
		void ForEachTrackedSection(
			TFunctionRef<void(UMovieSceneControlRigParameterSection*)> InControlRigSectionFunc,
			TFunctionRef<void(UMovieScene3DTransformSection*)> InTransformSectionFunc) const;

		/** Open BeginOffFrameEdit calls; live spreading is paused while non-zero. */
		int32 OffFrameEditDepth = 0;

		/** Advanced by Stop(); see GetOffFrameEditGeneration. */
		uint32 OffFrameEditGeneration = 0;

		/** Whole-section snapshots at the off-frame edit frame, spread by the outermost EndOffFrameEdit. */
		TArray<FControlSnapshot> OffFrameControlSnapshots;
		TArray<FActorSnapshot> OffFrameActorSnapshots;

		/**
		 * Poses whose key had not been committed yet - held until OnMovieSceneDataChanged observes the key at
		 * the pose frame (or discards them). FullDeltas are filled at commit time by ComputeCommittedControlDeltas.
		 */
		TMap<FRigControlKey, FControlSnapshot> PendingControlPoses;

		/**
		 * Per-section snapshot of every float channel's value, evaluated at the playhead, taken before an
		 * edit. ComputeCommittedControlDeltas diffs the committed key against this to recover the user's delta -
		 * needed because our ControlModified handler may run after the track editor has already keyed the
		 * channel, so the channel itself no longer holds the pre-edit value.
		 */
		struct FSectionBaseline
		{
			FFrameNumber Frame;
			TArray<float> ChannelValues;   // indexed by float channel index (GetChannels<FMovieSceneFloatChannel>())

			/** Section signature at snapshot time (pre-edit). Our ControlModified handler runs after the
			 * track editor has already keyed the section, so a snapshot-time signature is the reliable
			 * "before the edit" reference for the deferred commit detection in OnMovieSceneDataChanged. */
			FGuid SectionSignature;
		};
		TMap<TWeakObjectPtr<UMovieSceneControlRigParameterSection>, FSectionBaseline> SectionBaselines;

		/**
		 * Pre-edit snapshot of a transform section's 9 double channel values, evaluated at the playhead.
		 * The transform analogue of FSectionBaseline: transforms have no ControlModified-equivalent live
		 * callback, so DetectTransformEdits diffs the committed key against this baseline whenever the
		 * section signature advances (any tool - gizmo, pivot, motion trail, details panel - committing a
		 * key bumps the signature). Channel order matches UMovieScene3DTransformSection: 0..2 Location.X/Y/Z,
		 * 3..5 Rotation Roll/Pitch/Yaw, 6..8 Scale.X/Y/Z.
		 */
		struct FTransformBaseline
		{
			FFrameNumber Frame;
			double ChannelValues[9] = { 0,0,0, 0,0,0, 1,1,1 };

			/** Section signature at snapshot time (pre-edit); DetectTransformEdits compares against the live one. */
			FGuid SectionSignature;
		};
		TMap<TWeakObjectPtr<UMovieScene3DTransformSection>, FTransformBaseline> TransformSectionBaselines;

		/** Control Rigs whose ControlModified we are currently bound to (rebuilt as tracks come and go). */
		TArray<TWeakObjectPtr<UControlRig>> BoundControlRigs;

		/**
		 * Apply one pending pose to its channels: rewind the committed key at FrameAtStart to the
		 * pre-drag value, then spread the weighted delta (ApplyTimePosingDelta), sealing boundaries if
		 * enabled. Guarded by bApplyingPending. No-op when the delta on a channel is zero.
		 */
		void ApplyControlPose(FControlSnapshot& InSnapshot);
		void ApplyActorPose(FActorSnapshot& InSnapshot);

		/**
		 * Re-snapshot InSection's FSectionBaseline in place (re-evaluate every float channel at the pose
		 * frame + store the post-apply signature). Called at the tail of ApplyControlPose so a repeated
		 * edit at the same frame diffs against the just-applied state, not the stale pre-edit baseline:
		 * ApplyTimePosingDelta is not idempotent (it adds the weighted delta to every key in range and
		 * only the pose-frame key is rewound), so without this an AnimDetails slider drag - which fires
		 * ControlModified many times at one frame - or a second manual re-pose double-spreads the
		 * neighbours. The values are read from the channels (via Evaluate), not from the live rig value,
		 * so a control limit / clamp that changed what actually got keyed is captured. No-op when the
		 * section has no baseline (never tracked).
		 */
		void RebaselineControlSection(UMovieSceneControlRigParameterSection* InSection);

		/** OnMovieSceneDataChanged / OnGlobalTimeChanged subscriptions, live while bound. */
		FDelegateHandle DataChangedHandle;
		FDelegateHandle TimeChangedHandle;

		/** Re-entrancy guard: set while ApplyControlPose/ApplyActorPose mutate channels. */
		bool bApplyingPending = false;

		/** Raw back-pointer to the extension that owns this struct. Set in Start(), valid until Stop(). */
		FTimePosingSequencerExtension* OwningExtension = nullptr;

		bool bBound = false;
	};
}
