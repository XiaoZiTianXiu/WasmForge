// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Channels/MovieSceneChannel.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Containers/ArrayView.h"
#include "Curves/KeyHandle.h"
#include "Delegates/IDelegateInstance.h"
#include "Misc/FrameNumber.h"
#include "Misc/Guid.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "UObject/ObjectKey.h"
#include "UObject/WeakObjectPtr.h"

class FCurveEditor;
class ISequencer;
class UMovieSceneSection;
struct FMovieSceneFloatChannel;
struct FMovieSceneDoubleChannel;
struct ISwitchBoundaryInterface;

/**
 * Sequencer.SwitchBoundary.OccupiedLandingMode - how a switch key sweeping over a child key that enters the now-active
 * space re-expresses it. Shared by both the constraint and space adapters:
 *   0 = impose the boundary's local (the constraint offset, or the control's local in the target space);
 *   1 = keep the swept key's world;
 *   2 = keep world AND, if any key was net-swept, restore the child's original pose at the drag-start frame;
 *   3 = like 2, but the moving boundary also keeps the child's existing world at each frame (the offset changes).
 * Returns 0 while the tracker recompensates a switch-key move whose moving set includes non-switch keys.
 */
MOVIESCENETOOLS_API int32 GetSwitchBoundaryOccupiedLandingMode();

/**
 * One switch channel on a section (a Control Rig space-switch or constraint active channel) plus the identity
 * needed to find its companion transform channels. A boundary is a frame T where Eval(T) != Eval(T-1).
 */
struct FSwitchBoundaryChannel
{
	TWeakObjectPtr<UMovieSceneSection> Section;
	FMovieSceneChannel* SwitchChannel = nullptr;
	ISwitchBoundaryInterface* Owner = nullptr;

	/** Space/control identity (space channels). NAME_None for constraints. */
	FName ControlName = NAME_None;

	/** Constraint child identity (UTickableTransformConstraint::GetTargetHash). INDEX_NONE for spaces. */
	int32 ChildHash = INDEX_NONE;
};

/**
 * Snapshot of a boundary's own companion pair values (Time key T and sub-frame T-1), one entry per companion
 * channel in GetCompanionChannels order. Frozen before a switch-key drag so the moving pair keeps its authored values.
 */
struct FSwitchBoundaryPairValues
{
	TArray<TOptional<FMovieSceneFloatValue>>  FloatT;
	TArray<TOptional<FMovieSceneFloatValue>>  FloatT1;
	TArray<TOptional<FMovieSceneDoubleValue>> DoubleT;
	TArray<TOptional<FMovieSceneDoubleValue>> DoubleT1;

	// The last NewFrame this boundary's switch key was moved to. A continuous drag re-broadcasts contiguous positions
	// (each event's Frame == the previous event's NewFrame); a mismatch means the user released and grabbed a different
	// key (e.g. the same constraint's Off key after its On key), so the frozen values above are stale and must be
	// re-captured. Unset until the first move.
	TOptional<FFrameNumber> ContiguityAnchor;
};

/**
 * Re-expresses the authored frames the switch swept past into the now-active state, and rigidly relocates the
 * switch's own companion pair from (InOldFrame, InOldFrame-1) to (InNewFrame, InNewFrame-1). Tangents are re-solved
 * on the touched channels. The subsystem-specific re-expression is deferred to InReexpressFlippedFrames, invoked
 * (with the frames that flipped sides of the boundary) only when at least one frame flips. The caller resolves and
 * guards its own section/switch channel, reads the boundary state, and passes the companion channels in. The
 * constraint adapter additionally commits the switch key and recompensates the boundary (CompensateKey) after this
 * returns; this helper only relocates the pair and re-expresses the swept frames.
 */
MOVIESCENETOOLS_API void RelocateSweptSwitchBoundaryPair(
	const TArray<FMovieSceneFloatChannel*>& InFloatChannels,
	const TArray<FMovieSceneDoubleChannel*>& InDoubleChannels,
	FFrameNumber InOldFrame, FFrameNumber InNewFrame, bool bOldFrameAuthored,
	const FSwitchBoundaryPairValues& InCarriedPair,
	TFunctionRef<void(const TArray<FFrameNumber>& InFlipFrames)> InReexpressFlippedFrames);

/** True when the section's tick resolution is finer than its display rate (a 1-tick gap is sub-frame). */
MOVIESCENETOOLS_API bool IsSwitchBoundaryTickShorterThanFrame(const UMovieSceneSection* InSection);

/**
 * Winds the rotation keys in [InLo, InHi] against the key before them, then applies the shift given to the last key in range
 * to the following stretch. A key 1 sub-frame tick after the previous one starts fresh. Returns true if any value changed.
 */
MOVIESCENETOOLS_API bool WindSwitchBoundaryRotation(
	const UMovieSceneSection* InSection,
	const TArray<FMovieSceneFloatChannel*>& InFloatRotationChannels,
	const TArray<FMovieSceneDoubleChannel*>& InDoubleRotationChannels,
	FFrameNumber InLo, FFrameNumber InHi);

/**
 * Per-subsystem adapter that teaches the generic tracker how to discover boundaries and react to edits. One
 * concrete adapter exists per switch subsystem: constraints (MovieSceneTools) and Control Rig spaces (ControlRigEditor).
 */
struct ISwitchBoundaryInterface
{
	virtual ~ISwitchBoundaryInterface() = default;

	/** Enumerate the switch channels this adapter owns on the given section. */
	virtual void GetSwitchChannels(UMovieSceneSection* InSection, TArray<FSwitchBoundaryChannel>& OutChannels) = 0;

	/** Frames T where Eval(T) != Eval(T-1) on the switch channel (i.e. the boundary frames). */
	virtual void GetBoundaryFrames(const FSwitchBoundaryChannel& InBoundary, TArray<FFrameNumber>& OutFrames) = 0;

	/** (KeyHandle, Frame) for every key on the switch channel — used to diff switch-key add/move/delete. */
	virtual void GetSwitchKeys(const FSwitchBoundaryChannel& InBoundary, TArray<TPair<FKeyHandle, FFrameNumber>>& OutKeys) = 0;

	/** The companion transform channels (float and/or double) for this boundary's control/handle. */
	virtual void GetCompanionChannels(const FSwitchBoundaryChannel& InBoundary,
		TArray<FMovieSceneFloatChannel*>& OutFloatChannels,
		TArray<FMovieSceneDoubleChannel*>& OutDoubleChannels) = 0;

	/** Human-readable label for logging/diagnostics. */
	virtual FString DescribeBoundary(const FSwitchBoundaryChannel& InBoundary) const = 0;

	/** React to a switch-key DELETE. */
	virtual void OnSwitchKeyDeleted(const FSwitchBoundaryChannel& InBoundary,
		TArrayView<const FKeyAddOrDeleteEventItem> InDeletedItems, const TSharedPtr<ISequencer>& InSequencer) = 0;

	/** Rewrite the full transform set on one side of the boundary (side chosen by bCompPreviousTick). */
	virtual void CompensateAtBoundary(const FSwitchBoundaryChannel& InBoundary, FFrameNumber InBoundaryTime,
		bool bCompPreviousTick, const TSharedPtr<ISequencer>& InSequencer) = 0;

	/**
	 * When the switch key moved InOldFrame -> InNewFrame, re-project the stationary keys it swept over into the
	 * now-active space instead of dropping them. InCarriedPair supplies the boundary's genuine pair values.
	 * InDragStartFrame is the frame this switch key sat on when its drag began (stable across the drag), so keep-world
	 * scratch can be kept per switch key - two keys on one channel (a constraint On+Off) do not share state.
	 */
	virtual void RecompensateTraversedFrames(const FSwitchBoundaryChannel& InBoundary,
		FFrameNumber InOldFrame, FFrameNumber InNewFrame, bool bOldFrameAuthored, FFrameNumber InDragStartFrame,
		const FSwitchBoundaryPairValues& InCarriedPair, const TSharedPtr<ISequencer>& InSequencer) = 0;

	/** A switch-key drag finished (or state was invalidated by undo/teardown); adapters drop their per-drag keep-world scratch. */
	virtual void OnSwitchDragEnded() {}
};

/**
 * Owns all knowledge of switch boundaries and their shared transform keys for a track editor, detects edits to
 * them, and drives their compensation. One instance per track editor, fed adapters for each switch subsystem.
 */
class FSequencerSwitchBoundaryTracker
{
public:
	MOVIESCENETOOLS_API explicit FSequencerSwitchBoundaryTracker(TWeakPtr<ISequencer> InSequencer);
	MOVIESCENETOOLS_API ~FSequencerSwitchBoundaryTracker();

	/** Register a subsystem adapter (space and/or constraint). */
	MOVIESCENETOOLS_API void AddInterface(TSharedRef<ISwitchBoundaryInterface> InInterface);

	/** Begin tracking a section so its switch boundaries are detected and compensated. */
	MOVIESCENETOOLS_API void TrackSection(UMovieSceneSection* InSection);

	/** Stop tracking a section and unbind. */
	MOVIESCENETOOLS_API void UntrackSection(UMovieSceneSection* InSection);

	/** Stop tracking every section. */
	MOVIESCENETOOLS_API void UntrackAll();

	/** Rebuild transient state and reset baselines. Call from PostUndo/PostRedo. */
	MOVIESCENETOOLS_API void RebindAndResnapshot();

	/** Drive from the owning track editor's Tick. */
	MOVIESCENETOOLS_API void Tick();

	/**
	 * Dispatch a switch-channel key move/delete: resolve the boundary and route to the owning adapter. Called by the
	 * owning track editor's channel handlers, which keep the per-channel delegate bindings.
	 */
	MOVIESCENETOOLS_API void DispatchSwitchKeyMoved(UMovieSceneSection* InSection, const FMovieSceneChannel* InChannel,
		TArrayView<const FKeyMoveEventItem> InMovedItems);
	MOVIESCENETOOLS_API void DispatchSwitchKeyDeleted(UMovieSceneSection* InSection, const FMovieSceneChannel* InChannel,
		TArrayView<const FKeyAddOrDeleteEventItem> InDeletedItems);

	/**
	 * Queue a section whose keys a direct curve-editor / keyframe edit just changed, for deferred repair next Tick
	 * (this call lands where synchronous compensation is disallowed). No-op for untracked or already-owned sections.
	 */
	MOVIESCENETOOLS_API void EnqueueSectionForCompensation(UMovieSceneSection* InSection);

private:
	/** Snapshot of one switch channel and its boundary-adjacent companion keys. */
	struct FBoundarySnapshot
	{
		FSwitchBoundaryChannel Boundary;
		TArray<FFrameNumber> BoundaryFrames;
		TMap<FKeyHandle, FFrameNumber> SwitchKeys;                      // handle -> time
		TMap<FKeyHandle, TPair<FFrameNumber, double>> CompanionKeys;    // handle -> (frame, value), boundary-adjacent only

		// Value-diff baseline (per boundary frame T/T-1, indexed by companion channel) for detecting which side a value edit changed.
		TMap<FFrameNumber, TArray<double>> CompanionValuesByFrame;
	};

	/** Per-section tracking record. */
	struct FTrackedSection
	{
		TWeakObjectPtr<UMovieSceneSection> Section;
		FDelegateHandle SignatureHandle;
		FGuid LastSignature;
		TArray<FBoundarySnapshot> Boundaries;
	};

	void OnSectionSignatureChanged(TWeakObjectPtr<UMovieSceneSection> InSection);
	void SnapshotSection(FTrackedSection& InOutTracked);
	void SnapshotBoundary(FBoundarySnapshot& InOutSnapshot);
	void ProcessSection(FTrackedSection& InOutTracked);

	/**
	 * Repair every queued section's boundaries. Driven from Tick so it runs after the triggering edit's transaction
	 * has closed, taking its own undo step.
	 */
	void FlushPendingCompensations();

	/**
	 * Detect and repair one section's broken/edited switch boundaries, re-deriving every boundary from the section
	 * itself. Opens a transaction lazily on the first actual repair.
	 */
	void CompensateSection(UMovieSceneSection* InSection);

	/** Whether an in-flight switch-key move (Route A) already owns this section's boundary this burst. */
	bool IsCompanionBoundaryEditOwnedBySwitchMove(UMovieSceneSection* InSection) const;

	TArray<TSharedRef<ISwitchBoundaryInterface>> Interfaces;
	TMap<FObjectKey, FTrackedSection> TrackedSections;
	TSet<FObjectKey> PendingSections;
	TWeakPtr<ISequencer> WeakSequencer;

	/** Sections queued by EnqueueSectionForCompensation, drained by FlushPendingCompensations. */
	TSet<FObjectKey> PendingCompensations;

	/**
	 * Sections whose switch key moved this edit burst; the move (Route A) already recompensated the pair, so deferred
	 * Route B skips them. Cleared each Tick.
	 */
	TSet<FObjectKey> SwitchKeyMovedSections;

	/**
	 * Frames where a boundary sits on pre-existing authored content rather than one it merely slid onto - the only way
	 * to tell a user key from the boundary's own Time key once the switch moves off it (the two are byte-identical).
	 */
	TMap<FObjectKey, TMap<TTuple<const void*, FName, int32>, TSet<FFrameNumber>>> AuthoredBoundaryFrames;

	/**
	 * The switch's own companion pair (T / T-1) values, frozen from the first clean sample of a switch-key drag and
	 * carried across it so a later poisoned sample cannot replace them. Dropped only on a real pose change.
	 */
	TMap<FObjectKey, TMap<TTuple<const void*, FName, int32>, FSwitchBoundaryPairValues>> BoundaryPairValues;

	/**
	 * Per switch key: current frame -> the frame it sat on when its drag began. Re-keyed as the key moves, so each key
	 * (even two on one channel, a constraint On+Off) carries a stable drag-start that adapters key their keep-world scratch by.
	 */
	TMap<FObjectKey, TMap<TTuple<const void*, FName, int32>, TMap<FFrameNumber, FFrameNumber>>> KeyDragStarts;

	/** Whether the current drag's moving set includes non-switch keys (it then behaves like mode 0); unset until checked. */
	TOptional<bool> DragHasNonSwitchKeys;

	/** The owning sequencer's Curve Editor, or null when it is closed/unavailable. Used to read/restore selection. */
	TSharedPtr<FCurveEditor> ResolveCurveEditor() const;

	/** Makes Tick a no-op while a reaction runs (reactions can pump ForceEvaluate). */
	bool bHandlingEdit = false;

	/** Guards the synchronous, in-transaction reactions from re-entering when their own key writes broadcast events. */
	bool bReacting = false;

	/** True once a switch-key move has been processed; drives the drag-end cleanup of KeyDragStarts + adapter scratch in Tick. */
	bool bWasDraggingSwitchKeys = false;
};
