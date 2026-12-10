// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Items/NavigationToolSequence.h"
#include "NavigationToolDefines.h"
#include "ScopedTransaction.h"
#include "SequencerMarkedFrameHelper.h"
#include "Templates/UniquePtr.h"
#include "Widgets/Input/NumericTypeInterface.h"
#include "Widgets/SCompoundWidget.h"

class FName;
class FText;
class ISequencer;

namespace UE::SequenceNavigator
{

//class FNavigationToolSequence;
class INavigationToolView;
class SNavigationToolTreeRow;

/**
 * Base time column widget.
 * Subclass this widget to implement a time-based property column widget.
 */
class SNavigationToolTime : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SNavigationToolTime) {}
	SLATE_END_ARGS()

	virtual ~SNavigationToolTime() override = default;

	void Construct(const FArguments& InArgs
		, const FNavigationToolViewModelPtr& InItem
		, const TSharedRef<INavigationToolView>& InView
		, const TSharedRef<SNavigationToolTreeRow>& InRowWidget);

	bool CanEdit() const;

	//~ Begin SWidget
	virtual void Tick(const FGeometry& InGeometry, const double InCurrentTime, const float InDeltaTime) override;
	//~ End SWidget

protected:
	virtual FName GetStyleName() const;

	//~ Begin SNavigationToolTime

	virtual double GetFrameTimeValue() const = 0;

	virtual void OnFrameTimeValueChanged(const double InNewValue);
	virtual void OnFrameTimeValueCommitted(const double InNewValue, const ETextCommit::Type InCommitType);

	/** Flags the OnValueChanged echo SSpinBox fires after typed and arrow-key commits, then forwards
	 * to OnFrameTimeValueCommitted, so a commit is not applied twice */
	void OnSpinBoxValueCommitted(const double InNewValue, const ETextCommit::Type InCommitType);

	virtual void OnBeginSliderMovement();
	virtual void OnEndSliderMovement(const double InNewValue);

	virtual TSharedPtr<INumericTypeInterface<double>> GetNumericTypeInterface() const;

	virtual double GetDisplayRateDeltaFrameCount() const;

	/** Snaps a spinbox value to the nearest display-rate frame. The trailing-drag filter arms and
	 * compares with this same snap, which its correctness depends on. */
	FFrameNumber SnapToDisplayRateFrame(const double InValue) const;

	virtual FText GetTransactionText() const = 0;

	//~ End SNavigationToolTime

	TSharedPtr<ISequencer> GetSequencer() const;

	FNavigationToolViewModelWeakPtr WeakItem;
	TWeakPtr<INavigationToolView> WeakView;
	TWeakPtr<SNavigationToolTreeRow> WeakRowWidget;

	TUniquePtr<FScopedTransaction> UndoTransaction;

	/** Captured when a slider drag begins. See FMarkedFrameDragState. */
	Sequencer::FMarkedFrameDragState DragState;

	/** True when the last slider drag began with the left mouse button held, so the capture-loss net in Tick skips keyboard spins */
	bool bSliderMovementFromMouseDrag = false;

	/** True between a typed or arrow-key commit and the OnValueChanged echo SSpinBox fires after it,
	 * so the commit is not applied twice. An aborted press commits with no echo, so
	 * OnEndSliderMovement clears a stale flag. */
	bool bIgnoreNextFrameValueChanged = false;

	/** Armed at every slider drag end, because the spinbox can deliver one queued drag-move commit on the
	 * next tick, which must not apply through the typed path. Valid only through the frame after arming. */
	TOptional<FFrameNumber> TrailingDragFrameToIgnore;

	/** GFrameCounter value when TrailingDragFrameToIgnore was armed */
	uint64 TrailingDragFilterArmedFrame = 0;
};

} // namespace UE::SequenceNavigator
