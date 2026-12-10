// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Input/Reply.h"
#include "Misc/Optional.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class FDragDropEvent;
class ITableRow;
class STableViewBase;
enum class EItemDropZone;

namespace UE::ControlRigEditor
{
class FBakeConstraintsViewModel;
class FConstraintListItem;
class FConstraintsDetailsViewModel;
class FConstraintsListViewModel;
class FConstraintsViewportSelectionViewModel;
enum class EShowConstraints;

/** View for displaying the list of constraints active. */
class SConstraintList : public SCompoundWidget
{
public:

	SLATE_BEGIN_ARGS(SConstraintList) {}
		/** Invoked when the list should become visible (in case it's hidden, e.g. by an SExpandableArea). */
		SLATE_EVENT(FSimpleDelegate, OnRequestShow)
	SLATE_END_ARGS()

	void Construct(
		const FArguments& InArgs,
		const TSharedRef<FConstraintsListViewModel>& InListViewModel,
		const TSharedRef<FConstraintsDetailsViewModel>& InDetailsViewModel,
		const TSharedRef<FBakeConstraintsViewModel>& InBakeViewModel,
		const TSharedRef<FConstraintsViewportSelectionViewModel>& InViewportSelectionViewModel
		);

	//~ Begin SWidget interface
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	//~ End SWidget interface

private:

	TSharedPtr<FConstraintsListViewModel> ListViewModel;

	/** Authority for the constraints edited in the options details view; fed by this list's selection. */
	TSharedPtr<FConstraintsDetailsViewModel> DetailsViewModel;

	/** Holds the constraints to bake and the bake settings; fed by this list's selection. */
	TSharedPtr<FBakeConstraintsViewModel> BakeViewModel;

	/** Selects a constraint's targets in the viewport; handed to the rows, whose labels do so when clicked. */
	TSharedPtr<FConstraintsViewportSelectionViewModel> ViewportSelectionViewModel;

	/** List view displaying the constraints exposed by the view model. */
	TSharedPtr<SListView<TSharedPtr<FConstraintListItem>>> ListView;
	
	/** Invoked when the list should become visible (in case it's hidden, e.g. by an SExpandableArea). */
	FSimpleDelegate OnRequestShowDelegate;

	/** Guards against the selection <-> edited-objects sync feeding back into itself. */
	bool bIsSyncingSelection = false;

	/** Builds the row with the combo button used to pick which constraints to show. */
	TSharedRef<SWidget> CreateSelectionWidgetRow();
	/** Builds the combo button used to pick which constraints to show. */
	TSharedRef<SWidget> CreateSelectionComboButton();
	
	/** Builds the list view that displays the active constraints. */
	TSharedRef<SWidget> CreateConstraintListView();

	/** Builds the row hosting the compensate buttons and the Bake split control. */
	TSharedRef<SWidget> CreateButtonRow();
	/** Builds the button compensating the selected constraints' key at the current time. */
	TSharedRef<SWidget> CreateCompensateKeyButton();
	/** Builds the button compensating all of the selected constraints' keys. */
	TSharedRef<SWidget> CreateCompensateAllKeysButton();
	/** Builds the Bake button together with the combo that edits the settings it bakes with. */
	TSharedRef<SWidget> CreateBakeButtons();

	/** Whether any of the selected constraints can be compensated. */
	bool CanCompensate() const;
	/** Compensates the selected constraints' transform key at the current time. */
	void CompensateKey();
	/** Compensates all of the selected constraints' transform keys. */
	void CompensateAllKeys();

	/** Tooltip for the compensate buttons: describes the action, or why it is unavailable. */
	FText GetCompensateKeyToolTipText() const;
	FText GetCompensateAllKeysToolTipText() const;

	/** Tooltip for the Bake button: describes the action, or why it is unavailable. */
	FText GetBakeToolTipText() const;

	/** Generates a row widget for a single constraint item. */
	TSharedRef<ITableRow> OnGenerateRow(TSharedPtr<FConstraintListItem> InItem, const TSharedRef<STableViewBase>& OwnerTable);
	
	/** Validates a drag-drop reorder hovering over a row, returning the resolved drop zone. */
	TOptional<EItemDropZone> OnRowCanAcceptDrop(const FDragDropEvent& DragDropEvent, EItemDropZone DropZone, TSharedPtr<FConstraintListItem> TargetItem);
	/** Performs a drag-drop reorder when an item is dropped onto a row. */
	FReply OnRowAcceptDrop(const FDragDropEvent& DragDropEvent, EItemDropZone DropZone, TSharedPtr<FConstraintListItem> TargetItem);
	
	/** Deletes the constraint backing a row when its delete button is pressed. */
	void OnDeleteRowItem(const TSharedPtr<FConstraintListItem>& InItem);
	
	/** Refreshes the list view when the view model's item list changes. */
	void OnListChanged();

	/** Reports a user-driven selection change to the view model; ignores programmatic (Direct) selection to avoid echoing view-model-driven changes. */
	void OnListViewSelectionChanged(TSharedPtr<FConstraintListItem> InItem, ESelectInfo::Type InSelectInfo);
	
	/** Sets the current show-constraints mode from a menu selection. */
	void OnSelectShowConstraints(EShowConstraints InShowConstraints);

	/** Clears the stale row selection once the details view model stops editing selected objects (e.g. after a type change). */
	void OnEditedObjectsChanged();
};
}

