// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Delegates/Delegate.h"
#include "Internationalization/Text.h"
#include "UObject/WeakObjectPtr.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

class AActor;
class UControlRig;
class UObject;
class UTickableConstraint;
enum class EConstraintsManagerNotifyType;
struct FRigControlElement;

namespace UE::ControlRigEditor
{
class FConstraintListItem;
class FRigSelectionViewModel;

/** Constraints to show in Widget */
enum class EShowConstraints
{
	ShowSelected = 0x0,
	ShowLevelSequence = 0x1,
	ShowValid = 0x2,
	ShowAll = 0x3,
	Count
};

/** View model for views that display the list of constraints active. */
class FConstraintsListViewModel : public FNoncopyable
{
public:

	/** Broadcast whenever the list of items changes (e.g. after a show-constraints mode change). */
	DECLARE_MULTICAST_DELEGATE(FOnListChanged);

	/** Broadcast whenever the set of selected constraints changes. */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnSelectionChanged, TConstArrayView<TWeakObjectPtr<UTickableConstraint>>);

	explicit FConstraintsListViewModel(const TSharedRef<FRigSelectionViewModel>& InSelectionViewModel);
	~FConstraintsListViewModel();
	void OnConstraintsManagerNotify(EConstraintsManagerNotifyType InNotifyType, UObject* InObject);

	EShowConstraints GetShowConstraints() const { return ShowConstraints; }
	void SetShowConstraints(EShowConstraints InShowConstraints)
	{
		if (InShowConstraints != ShowConstraints)
		{
			ShowConstraints = InShowConstraints;
			RequestRefreshListAtEndOfFrame();
		}
	}

	/** Items currently exposed to the list view. */
	const TArray<TSharedPtr<FConstraintListItem>>& GetListItems() const { return ListItems; }

	/** Whether the current world has any constraint at all, regardless of the show-constraints filter. */
	bool HasAnyConstraints() const;

	/** Returns the items the view should select (e.g. freshly created or a just-reordered constraint); empty when there is none. */
	TArray<TSharedPtr<FConstraintListItem>> GetItemsToSelect() const;

	/**
	 * Requests that InConstraint become the selected row. If the current show-constraints filter hides it, the filter
	 * is first switched to ShowAll so it appears. The selection is applied through the OnListChanged broadcast.
	 */
	void SelectItem(UTickableConstraint* InConstraint);

	/**
	 * Requests that exactly InConstraints become the selected rows. Any hidden by the current show-constraints filter
	 * cause it to switch to ShowAll so they appear. The selection is applied through the OnListChanged broadcast.
	 */
	void SelectItems(TConstArrayView<TWeakObjectPtr<UTickableConstraint>> InConstraints);

	/** Broadcasts OnSelectionChanged with the given selection; called by the view when its selection changes. */
	void NotifySelectionChange(TConstArrayView<TWeakObjectPtr<UTickableConstraint>> InSelectedConstraints);

	/**
	 * Moves InItem so that it lands at InIndex (a drop position in the current list order) and notifies listeners.
	 * For now this only rearranges the item array; reordering the underlying constraint tick order will be added later.
	 */
	void MoveConstraintToIndex(const TSharedPtr<FConstraintListItem>& InItem, int32 InIndex);

	/** Removes the constraint backing InItem from the constraints manager. */
	void DeleteConstraints(TConstArrayView<TSharedPtr<FConstraintListItem>> InItems);

	/** Whether AddToggleConstraintKey is valid to call. */
	bool CanAddToggleConstraintKey() const;
	/** Adds an active key if needed and does the compensation when switching. */
	void AddToggleConstraintKey(const TSharedPtr<FConstraintListItem>& InItem) const;
	/** Whether the constraint backing InItem has any keys on its active channel in the focused sequence. */
	bool IsConstraintKeyed(const TSharedPtr<FConstraintListItem>& InItem) const;

	/** Whether the compensate actions are valid for any of InItems (dynamic-offset transform constraint, not look-at, with a sequencer). */
	bool CanCompensate(TConstArrayView<TSharedPtr<FConstraintListItem>> InItems) const;
	/** Compensates the constraints' transform key at the current sequencer time, as a single undo step. */
	void CompensateKey(TConstArrayView<TSharedPtr<FConstraintListItem>> InItems) const;
	/** Compensates all of the constraints' transform keys, as a single undo step. */
	void CompensateAllKeys(TConstArrayView<TSharedPtr<FConstraintListItem>> InItems) const;

	/** Delegate fired after the item list is rebuilt. */
	FOnListChanged& OnListChanged() { return OnListChangedDelegate; }

	/** Delegate fired when the set of selected constraints changes. */
	FOnSelectionChanged& OnSelectionChanged() { return OnSelectionChangedDelegate; }

	/** Display label for the given show-constraints mode. */
	FText GetShowConstraintsText(EShowConstraints InShowConstraints) const;
	/** Tooltip for the given show-constraints mode. */
	FText GetShowConstraintsTooltip(EShowConstraints InShowConstraints) const;

	/** Display label for the currently selected show-constraints mode. */
	FText GetShowConstraintsName() const { return GetShowConstraintsText(ShowConstraints); }
	/** Tooltip for the currently selected show-constraints mode. */
	FText GetShowConstraintsTooltip() const { return GetShowConstraintsTooltip(ShowConstraints); }

private:

	/** The viewport control selection, shared with the rest of the edit mode UI. Listened to so ShowSelected stays current. */
	const TSharedRef<FRigSelectionViewModel> SelectionViewModel;
	
	/** Source array backing the list view. */
	TArray<TSharedPtr<FConstraintListItem>> ListItems;
	/** Filters the constraints to show.*/
	EShowConstraints ShowConstraints = EShowConstraints::ShowLevelSequence;
	
	/** Constraints to select on the next refresh (accumulated as constraints are created, or set after a reorder); cleared once the list rebuilds. */
	TArray<TWeakObjectPtr<UTickableConstraint>> ConstraintsToSelect;
	
	/** Fired after ListItems is rebuilt. */
	FOnListChanged OnListChangedDelegate;

	/** Fired when the set of selected constraints changes. */
	FOnSelectionChanged OnSelectionChangedDelegate;

	/** Handle to the pending end-of-frame refresh, if one is scheduled. */
	FDelegateHandle RefreshOnEndFrameHandle;

	/** Reacts to a control rig control being (de)selected by refreshing the list when it tracks the selection. */
	void OnControlSelected(UControlRig* InControlRig, FRigControlElement* InControlElement, bool bInSelected) { RequestRefreshListIfShowingSelected(); }
	/** Reacts to the viewport actor selection changing (non control rig actors) by refreshing the list when it tracks the selection. */
	void OnActorSelectionChanged(const TArray<UObject*>& InNewSelection, bool bForceRefresh) { RequestRefreshListIfShowingSelected(); }
	/** Schedules a refresh only while ShowSelected is active, since that is the only mode whose contents depend on the selection. */
	void RequestRefreshListIfShowingSelected();

	/** Schedules a rebuild of the item list at the end of the current frame, coalescing repeated requests. */
	void RequestRefreshListAtEndOfFrame();
	/** Rebuilds the item list immediately and notifies listeners. Runs at end of frame via RefreshList(). */
	void RefreshList();

	/** Moves the item at InIndex one slot earlier, swapping its tick order with the item currently above it. */
	void MoveUp(int32 InIndex);
	/** Moves the item at InIndex one slot later, swapping its tick order with the item currently below it. */
	void MoveDown(int32 InIndex);
	/** Makes InTicksBefore a tick-order prerequisite of InTicksAfter. */
	void SetTickDependency(const TSharedPtr<FConstraintListItem>& InTicksBefore, const TSharedPtr<FConstraintListItem>& InTicksAfter) const;
};
}

