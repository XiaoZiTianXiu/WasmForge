// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SNavigationToolTime.h"
#include "Framework/Application/SlateApplication.h"
#include "ISequencer.h"
#include "Items/NavigationToolItemUtils.h"
#include "Items/NavigationToolMarker.h"
#include "NavigationToolStyle.h"
#include "NavigationToolView.h"
#include "ScopedTransaction.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/SNavigationToolTreeRow.h"

#define LOCTEXT_NAMESPACE "SNavigationToolTime"

namespace UE::SequenceNavigator
{

using namespace Sequencer;

void SNavigationToolTime::Construct(const FArguments& InArgs
	, const FNavigationToolViewModelPtr& InItem
	, const TSharedRef<INavigationToolView>& InView
	, const TSharedRef<SNavigationToolTreeRow>& InRowWidget)
{
	check(InItem.IsValid());
	WeakItem = InItem;
	WeakView = InView;
	WeakRowWidget = InRowWidget;

	ChildSlot
	[
		SNew(SSpinBox<double>)
		.Justification(ETextJustify::Center)
		.IsEnabled_Lambda([this]()
			{
				return CanEdit();
			})
		.Style(&FNavigationToolStyle::Get().GetWidgetStyle<FSpinBoxStyle>(GetStyleName()))
		.TypeInterface(GetNumericTypeInterface())
		.Value(this, &SNavigationToolTime::GetFrameTimeValue)
		.OnValueChanged(this, &SNavigationToolTime::OnFrameTimeValueChanged)
		.OnValueCommitted(this, &SNavigationToolTime::OnSpinBoxValueCommitted)
		.OnBeginSliderMovement(this, &SNavigationToolTime::OnBeginSliderMovement)
		.OnEndSliderMovement(this, &SNavigationToolTime::OnEndSliderMovement)
		.Delta(this, &SNavigationToolTime::GetDisplayRateDeltaFrameCount)
	];
}

bool SNavigationToolTime::CanEdit() const
{
	const FNavigationToolViewModelPtr Item = WeakItem.Pin();
	if (!Item.IsValid() || !Item->CanEdit())
	{
		return false;
	}

	// Frame moves are the one edit the marks lock blocks, and this column moves frames
	const TViewModelPtr<FNavigationToolMarker> Marker = WeakItem.ImplicitPin();
	return !Marker.IsValid() || Marker->CanEditMarkedFrame();
}

void SNavigationToolTime::Tick(const FGeometry& InGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(InGeometry, InCurrentTime, InDeltaTime);

	// A drag that loses mouse capture skips OnEndSliderMovement, leaving the transaction stuck open.
	// Close it like a normal drag end once the left button is released.
	if (UndoTransaction.IsValid()
		&& bSliderMovementFromMouseDrag
		&& !FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::LeftMouseButton))
	{
		OnEndSliderMovement(GetFrameTimeValue());
	}
}

FName SNavigationToolTime::GetStyleName() const
{
	return TEXT("SpinBox");
}

void SNavigationToolTime::OnFrameTimeValueChanged(const double InNewValue)
{
	// Typed and arrow-key commits fire OnValueCommitted then OnValueChanged with the same value.
	// The commit was already handled there, so skip the echo or it applies twice.
	if (bIgnoreNextFrameValueChanged)
	{
		bIgnoreNextFrameValueChanged = false;
		return;
	}

	// A drag that ended pinned at the clamp leaves one queued spin commit carrying the raw value,
	// delivered on the next tick. Drop it when it arrives. A mismatch within the window applies
	// normally with the filter kept armed. The queued commit cannot arrive later than the next
	// frame, so an older filter is stale and must not eat a genuine change.
	// Ctrl/Shift drags deliver the queued value unsnapped, so snap before comparing. Plain
	// deliveries arrive snapped, making the snap a no-op for them.
	if (TrailingDragFrameToIgnore.IsSet())
	{
		if (GFrameCounter > TrailingDragFilterArmedFrame + 1)
		{
			TrailingDragFrameToIgnore.Reset();
		}
		else if (SnapToDisplayRateFrame(InNewValue) == TrailingDragFrameToIgnore.GetValue())
		{
			TrailingDragFrameToIgnore.Reset();
			return;
		}
	}

	if (CanEdit())
	{
		OnFrameTimeValueCommitted(InNewValue, ETextCommit::Default);
	}
}

void SNavigationToolTime::OnSpinBoxValueCommitted(const double InNewValue, const ETextCommit::Type InCommitType)
{
	// Any commit means the drag's queued spin commit either already fired or never existed
	TrailingDragFrameToIgnore.Reset();

	// A drag-end commit (open drag transaction) has no OnValueChanged echo, so only flag outside drags
	if (!UndoTransaction.IsValid())
	{
		bIgnoreNextFrameValueChanged = true;
	}

	if (CanEdit())
	{
		OnFrameTimeValueCommitted(InNewValue, InCommitType);
	}
}

void SNavigationToolTime::OnFrameTimeValueCommitted(const double InNewValue, const ETextCommit::Type InCommitType)
{
}

void SNavigationToolTime::OnBeginSliderMovement()
{
	TrailingDragFrameToIgnore.Reset();

	if (!CanEdit())
	{
		return;
	}

	bSliderMovementFromMouseDrag = FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::LeftMouseButton);

	if (!UndoTransaction.IsValid())
	{
		UndoTransaction = MakeUnique<FScopedTransaction>(GetTransactionText());
	}

	int32 MarkedFrameIndex = INDEX_NONE;

	// Marker drags defer re-keys and structural rebuilds until the drag ends (see ModifyMarkedFrame)
	if (const TViewModelPtr<FNavigationToolMarker> Marker = WeakItem.ImplicitPin())
	{
		MarkedFrameIndex = Marker->GetMarkedFrameIndex();
		Marker->BeginInteractiveEdit(AsShared());
	}

	DragState.Capture(FFrameNumber(static_cast<int32>(GetFrameTimeValue())), MarkedFrameIndex);
}

void SNavigationToolTime::OnEndSliderMovement(const double InNewValue)
{
	// An aborted press (Escape before the drag threshold) commits with no OnValueChanged echo,
	// leaving the latch set. Clear it or it eats the next genuine change.
	bIgnoreNextFrameValueChanged = false;

	const TViewModelPtr<FNavigationToolMarker> Marker = WeakItem.ImplicitPin();
	const int32 MarkedFrameIndex = Marker.IsValid() ? Marker->GetMarkedFrameIndex() : INDEX_NONE;
	const FFrameNumber AppliedFrame(static_cast<int32>(GetFrameTimeValue()));

	// A drag that changed nothing net (Escape-cancelled or released at its start value) is cancelled
	// instead of depositing a no-op transaction. Compare the item's applied value, not the spinbox's,
	// because the drag clamp can move the mark even when the spinbox round-trips.
	if (UndoTransaction.IsValid()
		&& DragState.IsUnchanged(AppliedFrame, MarkedFrameIndex))
	{
		UndoTransaction->Cancel();
	}

	// Close the drag transaction first, because the flush below rebuilds the tree and can destroy this widget
	UndoTransaction.Reset();

	// A drag's last move leaves one queued spin commit that delivers on the next tick and is never
	// cleared on release. The queued value always snaps to the same frame as the release value, so
	// arming with that frame catches the delivery no matter which modifier keys were held. Arming
	// only on a value mismatch missed drags whose modifier was released together with the mouse button.
	TrailingDragFrameToIgnore = SnapToDisplayRateFrame(InNewValue);
	TrailingDragFilterArmedFrame = GFrameCounter;

	if (Marker.IsValid())
	{
		Marker->EndInteractiveEdit();
	}
}

TSharedPtr<INumericTypeInterface<double>> SNavigationToolTime::GetNumericTypeInterface() const
{
	if (const TSharedPtr<ISequencer> Sequencer = GetSequencer())
	{
		return Sequencer->GetNumericTypeInterface(ENumericIntent::Position);
	}
	return nullptr;
}

double SNavigationToolTime::GetDisplayRateDeltaFrameCount() const
{
	if (const TSharedPtr<ISequencer> Sequencer = GetSequencer())
	{
		return FSequencerMarkedFrameHelper::GetDisplayRateDeltaFrameCount(*Sequencer);
	}
	return 0.;
}

FFrameNumber SNavigationToolTime::SnapToDisplayRateFrame(const double InValue) const
{
	return FFrameNumber(static_cast<int32>(FMath::GridSnap(InValue, GetDisplayRateDeltaFrameCount())));
}

TSharedPtr<ISequencer> SNavigationToolTime::GetSequencer() const
{
	if (const TSharedPtr<INavigationToolView> View = WeakView.Pin())
	{
		return View->GetSequencer();
	}
	return nullptr;
}

} // namespace UE::SequenceNavigator

#undef LOCTEXT_NAMESPACE
