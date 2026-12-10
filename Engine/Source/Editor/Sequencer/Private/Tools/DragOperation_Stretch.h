// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "ISequencerEditTool.h"
#include "MVVM/Extensions/IStretchableExtension.h"
#include "Tools/EditToolDragOperations.h"
#include "Tools/SequencerSnapField.h"

class FSequencerSnapField;

namespace UE
{
namespace Sequencer
{


class FEditToolDragOperation_Stretch : public FEditToolDragOperation, public IStretchOperation, public ISnapCandidate
{
public:

	FEditToolDragOperation_Stretch(FSequencer& InSequencer, EStretchConstraint InStretchConstraint, FFrameNumber InDragStartPosition);

	void DoNotSnapTo(TSharedPtr<FViewModel> Model) override;
	bool InitiateStretch(TSharedPtr<FViewModel> Controller, TSharedPtr<IStretchableExtension> Target, int32 Priority, const FStretchParameters& InParams) override;

	void OnBeginDrag(const FPointerEvent& MouseEvent, FVector2D LocalMousePos, const FVirtualTrackArea& VirtualTrackArea) override;
	void OnDrag(const FPointerEvent& MouseEvent, FVector2D LocalMousePos, const FVirtualTrackArea& VirtualTrackArea) override;
	void OnEndDrag( const FPointerEvent& MouseEvent, FVector2D LocalMousePos, const FVirtualTrackArea& VirtualTrackArea) override;
	void OnDragAbandoned() override;
	FCursorReply GetCursor() const override;
	int32 OnPaint(const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId) const override;

	bool IsKeyApplicable(FKeyHandle KeyHandle, const FViewModelPtr& Owner) const override;
	bool AreSectionBoundsApplicable(UMovieSceneSection* Section) const override;
	bool AreSectionCustomSnapsApplicable(UMovieSceneSection* Section) const override;

private:
	/** Compute the drag time for the mouse position, snapped per the sequencer's snap settings. */
	FFrameTime ComputeSnappedDragTime(const FVector2D& InLocalMousePosition, const FVirtualTrackArea& InVirtualTrackArea) const;

	struct FStretchTarget
	{
		FStretchParameters Params;
		int32 Priority = 0;
	};
	TMap<TSharedPtr<IStretchableExtension>, FStretchTarget> StretchTargets;

	TSet<UMovieSceneSection*> SnapExclusion;

	TUniquePtr<FSequencerSnapField> SnapField;

	FStretchParameters GlobalParameters;

	FFrameNumber DragStartPosition;

	EStretchConstraint StretchConstraint;
};

} // namespace Sequencer
} // namespace UE

