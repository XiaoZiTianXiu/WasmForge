// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DragOperation_Stretch.h"
#include "MVVM/ViewModels/ViewModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "MVVM/Selection/Selection.h"
#include "SequencerSettings.h"

#include "Sequencer.h"
#include "MVVM/ViewModels/SectionModel.h"
#include "MVVM/ViewModels/VirtualTrackArea.h"

#define LOCTEXT_NAMESPACE "FEditToolDragOperation_Stretch"

namespace UE
{
namespace Sequencer
{

FEditToolDragOperation_Stretch::FEditToolDragOperation_Stretch(FSequencer& InSequencer, EStretchConstraint InStretchConstraint, FFrameNumber InDragStartPosition)
	: FEditToolDragOperation(InSequencer)
	, DragStartPosition(InDragStartPosition)
	, StretchConstraint(InStretchConstraint)
{
	GlobalParameters.Anchor = GlobalParameters.Handle = InDragStartPosition.Value;
}

bool FEditToolDragOperation_Stretch::InitiateStretch(TSharedPtr<FViewModel> Controller, TSharedPtr<IStretchableExtension> Target, int32 Priority, const FStretchParameters& InParams)
{
	if (!ensure(InParams.IsValid()))
	{
		return false;
	}

	if (FStretchTarget* ExistingTarget = StretchTargets.Find(Target))
	{
		if (ExistingTarget->Priority < Priority)
		{
			ExistingTarget->Params = InParams;
			ExistingTarget->Priority = Priority;
			return true;
		}
	}
	else
	{
		StretchTargets.Add(Target, FStretchTarget{ InParams, Priority });
		return true;
	}

	return false;
}

void FEditToolDragOperation_Stretch::DoNotSnapTo(TSharedPtr<FViewModel> Model)
{
	if (FSectionModel* SectionModel = Model->CastThis<FSectionModel>())
	{
		SnapExclusion.Add(SectionModel->GetSection());
	}
}

void FEditToolDragOperation_Stretch::OnBeginDrag(const FPointerEvent& MouseEvent, FVector2D LocalMousePos, const FVirtualTrackArea& VirtualTrackArea)
{
	ResetPendingDragUpdate();

	TArray<IStretchableExtension*> AllStretchables;

	for (FViewModelPtr SelectedModel : Sequencer.GetViewModel()->GetSelection()->TrackArea)
	{
		if (TViewModelPtr<IStretchableExtension> Stretchable = SelectedModel.ImplicitCast())
		{
			Stretchable->OnInitiateStretch(*this, StretchConstraint, &GlobalParameters);
		}
	}

	Transaction = MakeUnique<FScopedTransaction>(LOCTEXT("StretchTransaction", "Stretch"));

	FStretchScreenParameters ScreenParameters;
	ScreenParameters.DragStartPosition   = DragStartPosition;
	ScreenParameters.CurrentDragPosition = DragStartPosition;
	ScreenParameters.LocalMousePos       = LocalMousePos;
	ScreenParameters.MouseEvent          = &MouseEvent;
	ScreenParameters.VirtualTrackArea    = &VirtualTrackArea;

	FStretchParameters TempParams;
	const bool bUseGlobalParams = MouseEvent.IsAltDown() == false;

	for (auto TargetIt = StretchTargets.CreateIterator(); TargetIt; ++TargetIt)
	{
		FStretchParameters* Params = &TargetIt.Value().Params;
		if (bUseGlobalParams)
		{
			// Ensure the TempParams match the global ones (in-case something overwrote them)
			TempParams = GlobalParameters;
			Params = &TempParams;
		}

		EStretchResult Result = TargetIt.Key()->OnBeginStretch(*this, ScreenParameters, Params);

		// Don't drag if the parameters are invalid
		if (Result == EStretchResult::Failure)
		{
			TargetIt.RemoveCurrent();
		}
	}

	SnapField = MakeUnique<FSequencerSnapField>();
	SnapField->Initialize(Sequencer, *this);
	SnapField->AddExplicitSnap(FSnapPoint{FSnapPoint::CustomSection, DragStartPosition });
	SnapField->Finalize();
}

FFrameTime FEditToolDragOperation_Stretch::ComputeSnappedDragTime(const FVector2D& InLocalMousePosition, const FVirtualTrackArea& InVirtualTrackArea) const
{
	FFrameTime CurrentTime = InVirtualTrackArea.PixelToFrame(InLocalMousePosition.X);

	if (Settings && Settings->GetIsSnapEnabled())
	{
		constexpr float PixelSnapWidth = 10.f;

		const float SnapThresholdPx = InVirtualTrackArea.PixelToSeconds(PixelSnapWidth) - InVirtualTrackArea.PixelToSeconds(0.f);
		const int32 SnapThreshold = (SnapThresholdPx * Sequencer.GetFocusedTickResolution()).FloorToFrame().Value;

		TOptional<FSequencerSnapField::FSnapResult> SnappedResult = SnapField->Snap(CurrentTime.RoundToFrame(), SnapThreshold);
		if (SnappedResult.IsSet())
		{
			CurrentTime = SnappedResult->SnappedTime;
		}
	}

	if (Settings && Settings->GetForceWholeFrames())
	{
		CurrentTime = FFrameRate::Snap(CurrentTime, Sequencer.GetFocusedTickResolution(), Sequencer.GetFocusedDisplayRate());
	}

	return CurrentTime;
}

void FEditToolDragOperation_Stretch::OnDrag(const FPointerEvent& MouseEvent, FVector2D LocalMousePos, const FVirtualTrackArea& VirtualTrackArea)
{
	// Coalesce the O(keys) stretch-target rewrites to a bounded per-frame cost
	if (!ShouldApplyDragUpdate(MouseEvent, LocalMousePos, VirtualTrackArea))
	{
		return;
	}

	MovieScene::FScopedSignedObjectModifyDefer DeferMarkAsChanged(true);

	const FFrameTime CurrentTime = ComputeSnappedDragTime(LocalMousePos, VirtualTrackArea);

	FStretchScreenParameters ScreenParameters;
	ScreenParameters.DragStartPosition   = DragStartPosition;
	ScreenParameters.CurrentDragPosition = CurrentTime;
	ScreenParameters.LocalMousePos       = LocalMousePos;
	ScreenParameters.MouseEvent          = &MouseEvent;
	ScreenParameters.VirtualTrackArea    = &VirtualTrackArea;

	FStretchParameters TempParams;
	const bool bUseGlobalParams = MouseEvent.IsAltDown() == false;

	for (TPair<TSharedPtr<IStretchableExtension>, FStretchTarget>& Pair : StretchTargets)
	{
		FStretchParameters* Params = &Pair.Value.Params;
		if (bUseGlobalParams)
		{
			// Ensure the TempParams match the global ones (in-case something overwrote them)
			TempParams = GlobalParameters;
			Params = &TempParams;
		}
		Pair.Key->OnStretch(*this, ScreenParameters, Params);
	}
}

void FEditToolDragOperation_Stretch::OnEndDrag( const FPointerEvent& MouseEvent, FVector2D LocalMousePos, const FVirtualTrackArea& VirtualTrackArea)
{
	// Re-apply at the release position so the stretch targets match the release state
	ApplyReleaseDragUpdate(MouseEvent, LocalMousePos, VirtualTrackArea);

	// Snapped so the committed stretch lands on the same time the drag last applied
	FStretchScreenParameters ScreenParameters;
	ScreenParameters.DragStartPosition   = DragStartPosition;
	ScreenParameters.CurrentDragPosition = ComputeSnappedDragTime(LocalMousePos, VirtualTrackArea);
	ScreenParameters.LocalMousePos       = LocalMousePos;
	ScreenParameters.MouseEvent          = &MouseEvent;
	ScreenParameters.VirtualTrackArea    = &VirtualTrackArea;

	FStretchParameters TempParams;
	const bool bUseGlobalParams = MouseEvent.IsAltDown() == false;

	for (TPair<TSharedPtr<IStretchableExtension>, FStretchTarget>& Pair : StretchTargets)
	{
		FStretchParameters* Params = &Pair.Value.Params;
		if (bUseGlobalParams)
		{
			// Ensure the TempParams match the global ones (in-case something overwrote them)
			TempParams = GlobalParameters;
			Params = &TempParams;
		}

		Pair.Key->OnEndStretch(*this, ScreenParameters, Params);
	}

	Transaction.Reset();
}

void FEditToolDragOperation_Stretch::OnDragAbandoned()
{
	// Cancel any coalesced update, it must not replay after the transaction closes
	ResetPendingDragUpdate();

	Transaction.Reset();
}

bool FEditToolDragOperation_Stretch::IsKeyApplicable(FKeyHandle KeyHandle, const FViewModelPtr& Owner) const
{
	TSharedPtr<FChannelModel> Channel = Owner.ImplicitCast();
	return !Channel || !SnapExclusion.Contains(Channel->GetSection());
}

bool FEditToolDragOperation_Stretch::AreSectionBoundsApplicable(UMovieSceneSection* Section) const
{
	return !SnapExclusion.Contains(Section);
}

bool FEditToolDragOperation_Stretch::AreSectionCustomSnapsApplicable(UMovieSceneSection* Section) const
{
	return !SnapExclusion.Contains(Section);
}

FCursorReply FEditToolDragOperation_Stretch::GetCursor() const
{
	return FCursorReply::Cursor(EMouseCursor::ResizeLeftRight);
}

int32 FEditToolDragOperation_Stretch::OnPaint(const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId) const
{
	return LayerId;
}

} // namespace Sequencer
} // namespace UE

#undef LOCTEXT_NAMESPACE

