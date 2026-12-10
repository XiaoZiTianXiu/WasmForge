// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Input/CursorReply.h"
#include "Input/Events.h"
#include "Curves/KeyHandle.h"
#include "SequencerDragUpdateCoalescer.h"
#include "SequencerSelectedKey.h"
#include "ISequencerEditTool.h"
#include "SequencerHotspots.h"
#include "ScopedTransaction.h"
#include "Tools/SequencerSnapField.h"
#include "Channels/MovieSceneChannelHandle.h"
#include "MVVM/Extensions/IDraggableTrackAreaExtension.h"
#include "MVVM/Extensions/ISectionDragOwnerExtension.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "MVVM/ViewModels/VirtualTrackArea.h"
#include "MovieSceneTrack.h"


class FSequencer;
class FSlateWindowElementList;
class USequencerSettings;

namespace UE
{
namespace Sequencer
{

class IDraggableTrackAreaExtension;
class FSectionModel;
class FTrackModel;

} // namespace Sequencer
} // namespace UE



enum class ESequencerMoveOperationType
{
	MoveKeys     = 1<<0,
	MoveSections = 1<<1,
};
ENUM_CLASS_FLAGS(ESequencerMoveOperationType)

/**
 * Abstract base class for drag operations that handle an operation for an edit tool.
 */
class FEditToolDragOperation
	: public UE::Sequencer::ISequencerEditToolDragOperation
{
public:

	/** Create and initialize a new instance. */
	FEditToolDragOperation( FSequencer& InSequencer );

public:

	// ISequencerEditToolDragOperation interface

	virtual FCursorReply GetCursor() const override;
	virtual int32 OnPaint(const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId) const override;
	virtual void OnDragAbandoned() override;

protected:

	/** begin a new scoped transaction for this drag */
	void BeginTransaction( TSet<UMovieSceneSection*>& Sections, const FText& TransactionDesc );

	/** End an existing scoped transaction if one exists */
	void EndTransaction();

	virtual void GetSections(TArray<UMovieSceneSection*>& OutSections) {}

	/** Get the bounds within which the specified section can be resized based on its surrounding sections */
	TRange<FFrameNumber> GetSectionBoundaries(const UMovieSceneSection* Section);

	/** Returns true when the update should apply inline now, false after coalescing it for the pre-paint flush.
	 * A coalesced update reaches OnDrag with every pressed-button query answering false, so OnDrag
	 * must not branch on pressed buttons. */
	bool ShouldApplyDragUpdate(const FPointerEvent& InPointerEvent
		, const FVector2D& InLocalMousePosition, const UE::Sequencer::FVirtualTrackArea& InVirtualTrackArea);

	/** Reset the coalescer for a new drag. */
	void ResetPendingDragUpdate();

	/** Replay OnDrag at the exact release state. Does nothing when the drag never updated. */
	void ApplyReleaseDragUpdate(const FPointerEvent& InPointerEvent
		, const FVector2D& InLocalMousePosition, const UE::Sequencer::FVirtualTrackArea& InVirtualTrackArea);

private:

	/** Snapshot of a coalesced drag update. The stored event keeps only positions, the effecting button, and modifiers. */
	struct FPendingDragUpdate
	{
		FPointerEvent MouseEvent;
		FVector2D LocalMousePos;
		UE::Sequencer::FVirtualTrackArea VirtualTrackArea;
	};

	void ReplayOnDrag(const FPendingDragUpdate& InUpdate);

	/** Coalesces drag updates, keeping the newest for the pre-paint flush. */
	UE::Sequencer::TDragUpdateCoalescer<FPendingDragUpdate> DragUpdateCoalescer;

protected:

	/** Scoped transaction for this drag operation */
	TUniquePtr<FScopedTransaction> Transaction;

	/** The current sequencer settings, cached on construction */
	const USequencerSettings* Settings;

	/** Reference to the sequencer itself */
	FSequencer& Sequencer;
};


/**
 * An operation to resize a section by dragging its left or right edge
 */
class FResizeSection
	: public FEditToolDragOperation
{
public:

	/** Create and initialize a new instance. */
	FResizeSection( FSequencer& InSequencer, bool bInDraggingByEnd, bool bIsSlipping );

public:

	// FEditToolDragOperation interface

	virtual void OnBeginDrag(const FPointerEvent& MouseEvent, FVector2D LocalMousePos, const UE::Sequencer::FVirtualTrackArea& VirtualTrackArea) override;
	virtual void OnDrag(const FPointerEvent& MouseEvent, FVector2D LocalMousePos, const UE::Sequencer::FVirtualTrackArea& VirtualTrackArea) override;
	virtual void OnEndDrag(const FPointerEvent& MouseEvent, FVector2D LocalMousePos, const UE::Sequencer::FVirtualTrackArea& VirtualTrackArea) override;
	virtual void OnDragAbandoned() override;
	virtual FCursorReply GetCursor() const override { return FCursorReply::Cursor( EMouseCursor::ResizeLeftRight ); }

private:

	/** End-of-drag bookkeeping shared by the released and abandoned paths */
	void FinishDrag(const bool bInIsDilating);

	/** The sections we are interacting with */
	TSet<UMovieSceneSection*> Sections;

	/********************************************************/
	struct FPreDragChannelData
	{
		/** Weak handle to the base channel ptr */
		FMovieSceneChannelHandle Channel;

		/** Array of all the handles in the section at the start of the drag */
		TArray<FKeyHandle> Handles;
		/** Array of all the above handle's times, one per index of Handles */
		TArray<FFrameNumber> FrameNumbers;
	};

	struct FPreDragSectionData
	{
		/** Pointer to the ISequencerSection in the drag, null when the section has no model */
		ISequencerSection* SequencerSection = nullptr;

		/** Pointer to the movie section, this section is only valid during a drag operation*/
		UMovieSceneSection* MovieSection = nullptr;
		/** The initial range of the section before it was resized */
		TRange<FFrameNumber> InitialRange;
		/** Array of all the channels in the section before it was resized */
		TArray<FPreDragChannelData> Channels;
	};
	TArray<FPreDragSectionData> PreDragSectionData;

	/** true if dragging  the end of the section, false if dragging the start */
	bool bDraggingByEnd;

	/** true if slipping, adjust only the start offset */
	bool bIsSlipping;

	/** True while the drag is dilating, used by the abandon path which has no release event */
	bool bIsDilating;

	/** Time where the mouse is pressed */
	FFrameTime MouseDownTime;

	/** The section start or end times when the mouse is pressed */
	TMap<TWeakObjectPtr<UMovieSceneSection>, FFrameNumber> SectionInitTimes;

	/** Optional snap field to use when dragging */
	TOptional<FSequencerSnapField> SnapField;

#if WITH_EDITOR
	/** Held for the drag's duration. This operation notifies the owning track via
	 *  OnSectionMoved itself, so it suppresses the duplicate notification that a
	 *  section's range setters would otherwise emit. */
	TOptional<UE::MovieScene::FScopedSuppressOnSectionMovedNotify> SuppressAutoSectionMovedNotify;
#endif

protected:
	void GetSections(TArray<UMovieSceneSection*>& OutSections) override { OutSections = Sections.Array(); }
};

/**
 * This drag operation handles moving both keys and sections depending on what you have selected.
 */
class FMoveKeysAndSections
	: public FEditToolDragOperation
	, public UE::Sequencer::IDragOperation
{
public:

	FMoveKeysAndSections(FSequencer& InSequencer, ESequencerMoveOperationType InMoveType);
	virtual ~FMoveKeysAndSections() override;

	// FEditToolDragOperation interface
	virtual void OnBeginDrag(const FPointerEvent& MouseEvent, FVector2D LocalMousePos, const UE::Sequencer::FVirtualTrackArea& VirtualTrackArea) override;
	virtual void OnDrag(const FPointerEvent& MouseEvent, FVector2D LocalMousePos, const UE::Sequencer::FVirtualTrackArea& VirtualTrackArea) override;
	virtual void OnEndDrag(const FPointerEvent& MouseEvent, FVector2D LocalMousePos, const UE::Sequencer::FVirtualTrackArea& VirtualTrackArea) override;
	virtual void OnDragAbandoned() override;
	virtual FCursorReply GetCursor() const override { return FCursorReply::Cursor(EMouseCursor::CardinalCross); }
	virtual int32 OnPaint(const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId) const override;
	// ~FEditToolDragOperation interface

	/* UE::Sequencer:IDragOperation Interface */
	virtual void AddSnapTime(FFrameNumber SnapTime) override;
	virtual void AddModel(TSharedPtr<UE::Sequencer::FViewModel> Model) override;

	/* ISequencerEditToolDragOperation */
	virtual TSharedPtr<UE::Sequencer::FViewModel> GetDragOwnerTrackModel() const override;

protected:
	/** End-of-drag bookkeeping shared by the released and abandoned paths */
	void FinishDrag();

	/** Calculate the possible horizontal movement we can, constrained by sections running into things. */
	TOptional<FFrameNumber> GetMovementDeltaX(const FPointerEvent& MouseEvent, FFrameTime MouseTime);

	/** Move selected sections, if any. */
	bool HandleSectionMovement(FFrameTime MouseTime, FVector2D VirtualMousePos, FVector2D LocalMousePos, TOptional<FFrameNumber> MaxDeltaX, FFrameNumber DesiredDeltaX);
	/** Move selected keys, if any. */
	void HandleKeyMovement(const FPointerEvent& MouseEvent, TOptional<FFrameNumber> MaxDeltaX, FFrameNumber DesiredDeltaX);
	/** Move selected marked frames, if any. */
	void HandleMarkedFrameMovement(TOptional<FFrameNumber> MaxDeltaX, FFrameNumber DesiredDeltaX);

	void OnSequencerNodeTreeUpdated();

	/** Calls Modify on sections that own keys we're moving, as the need to be notified the data is about to change too. */
	void ModifyNonSelectedSections();

	/** Snap the play time to the dragged keys when they all sit on the same time.
	 * Fetches the key times unless the caller provides them. */
	void SnapPlayTimeToDraggedKey(const FPointerEvent& InPointerEvent, const TConstArrayView<FFrameNumber> InKeyTimes = TConstArrayView<FFrameNumber>());

protected:
	/** True after the drag's first full apply, so a zero-delta skip can never suppress it */
	bool bAppliedFirstUpdate = false;

	/** True when the left button was held as this drag began. Pinned then, replayed updates carry no pressed-button set. */
	bool bLeftButtonDrag = false;

	/** Array of models that we're moving. */
	TSet<TWeakPtr<UE::Sequencer::IDraggableTrackAreaExtension>> DraggedItems;

	/** Array of sections that we're moving. */
	TSet<UMovieSceneSection*> Sections;

	/** Set of keys that are being moved. */
	TSet<FSequencerSelectedKey> Keys;
	TArray<FSequencerSelectedKey> KeysAsArray;

	/** Dragged mark indices and the start frame this drag last wrote to each, compared each
	 * update to detect the marks changing under a held drag */
	TMap<int32, FFrameNumber> MarkedFrameStartFrames;

	/** True once this drag has written to any mark, so a drag stopped by the stale guard still sorts
	 * and remaps the marks it already moved */
	bool bMovedAnyMarkedFrames = false;

	/** What was the time of the mouse for the previous frame? Used to calculate a per-frame delta. */
	FFrameTime MouseTimePrev;

	/** The position of the mouse when the last section move occurred */
	TOptional<float> PrevMousePosY;

	/** Array of relative offsets for each selected item. Keys + Sections are both added to this array. */
	TArray<FFrameNumber> RelativeSnapOffsets;

	/** Store the row each section starts on when we start dragging. */
	TArray<UE::Sequencer::FInitialRowIndex> InitialSectionRowIndicies;

	/** Array of sections and owners that we called Modify on because we're editing keys that belong to these sections, but not actually moving these sections. */
	TSet<UObject*> ModifiedNonSelectedObjects;

	/** Unique channels to hint and their sections, built once because KeysAsArray is fixed for the drag */
	TArray<TPair<TWeakPtr<UE::Sequencer::FChannelModel>, UMovieSceneSection*>> UniqueChannelsToHint;

	/** Per-tick pinned channels, a member so the storage is reused across drag ticks */
	TArray<TSharedPtr<UE::Sequencer::FChannelModel>> ChannelsToHint;

	/** Per-tick hint record, a member so its storage is reused across drag ticks */
	UE::Sequencer::FInteractiveKeyEditHintRecord KeyEditHintRecord;

	/** Set once the unique channels have been gathered from the drag's fixed key set */
	bool bUniqueChannelsToHintBuilt = false;

	/** Optional snap field to use when dragging */
	TOptional<FSequencerSnapField> SnapField;

	/** If the user is moving them via clicking on the Section then we'll allow vertical re-arranging, otherwise not. */
	bool bAllowVerticalMovement;

	/** Cached drag owner track model (computed in AddModel) */
	TWeakPtr<UE::Sequencer::FViewModel> CachedDragOwnerTrackModel;

	/**
	 * Virtual track area captured from the most recent drag update. OnPaint uses this so section
	 * drop previews are drawn in the coordinate space of the track area the drag is happening in
	 * (pinned or main), rather than always assuming the main track area.
	 */
	TOptional<UE::Sequencer::FVirtualTrackArea> DragVirtualTrackArea;

#if WITH_EDITOR
	/** Held for the drag's duration. This operation notifies the owning track via
	 *  OnSectionMoved itself, so it suppresses the duplicate notification that a
	 *  section's range setters would otherwise emit. */
	TOptional<UE::MovieScene::FScopedSuppressOnSectionMovedNotify> SuppressAutoSectionMovedNotify;
#endif

protected:
	void GetSections(TArray<UMovieSceneSection*>& OutSections) override { OutSections = Sections.Array(); }
};

/**
 * Operation to drag-duplicate the currently selected keys and sections.
 */
class FDuplicateKeysAndSections : public FMoveKeysAndSections
{
public:

	FDuplicateKeysAndSections( FSequencer& InSequencer, ESequencerMoveOperationType Type)
		: FMoveKeysAndSections(InSequencer, Type)
	{}

public:

	virtual void OnBeginDrag(const FPointerEvent& MouseEvent, FVector2D LocalMousePos, const UE::Sequencer::FVirtualTrackArea& VirtualTrackArea) override;
	virtual void OnEndDrag(const FPointerEvent& MouseEvent, FVector2D LocalMousePos, const UE::Sequencer::FVirtualTrackArea& VirtualTrackArea) override;
};

/**
 * An operation to change a section's ease in/out by dragging its left or right handle
 */
class FManipulateSectionEasing
	: public FEditToolDragOperation
{
public:

	/** Create and initialize a new instance. */
	FManipulateSectionEasing( FSequencer& InSequencer, TWeakObjectPtr<UMovieSceneSection> InSection, bool bEaseIn );

public:

	// FEditToolDragOperation interface

	virtual void OnBeginDrag(const FPointerEvent& MouseEvent, FVector2D LocalMousePos, const UE::Sequencer::FVirtualTrackArea& VirtualTrackArea) override;
	virtual void OnDrag(const FPointerEvent& MouseEvent, FVector2D LocalMousePos, const UE::Sequencer::FVirtualTrackArea& VirtualTrackArea) override;
	virtual void OnEndDrag(const FPointerEvent& MouseEvent, FVector2D LocalMousePos, const UE::Sequencer::FVirtualTrackArea& VirtualTrackArea) override;
	virtual FCursorReply GetCursor() const override { return FCursorReply::Cursor( EMouseCursor::ResizeLeftRight ); }

private:

	/** The sections we are interacting with */
	TWeakObjectPtr<UMovieSceneSection> WeakSection;

	/** true if editing the section's ease in, false for ease out */
	bool bEaseIn;

	/** Time where the mouse is pressed */
	FFrameTime MouseDownTime;

	/** The section ease in/out when the mouse was pressed */
	TOptional<int32> InitValue;

	/** Optional snap field to use when dragging */
	TOptional<FSequencerSnapField> SnapField;
};
