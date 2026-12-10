// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DragAndDrop/DecoratedDragDropOp.h"
#include "Editor/Constraints/ViewModels/List/ConstraintListItem.h"
#include "Misc/Attribute.h"
#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"

class STableViewBase;

namespace UE::ControlRigEditor
{
/** Drag-drop payload carrying the constraint list item being reordered. */
class FConstraintListItemDragDropOp : public FDecoratedDragDropOp
{
public:
	DRAG_DROP_OPERATOR_TYPE(FConstraintListItemDragDropOp, FDecoratedDragDropOp)

	static TSharedRef<FConstraintListItemDragDropOp> New(const TSharedPtr<FConstraintListItem>& InItem);

	TSharedPtr<FConstraintListItem> GetItem() const { return Item; }

private:
	TSharedPtr<FConstraintListItem> Item;
};

class FConstraintsListViewModel;
class FConstraintsViewportSelectionViewModel;

/** Fired when the row's delete button is pressed; carries the item to delete. */
DECLARE_DELEGATE_OneParam(FOnDeleteConstraintListItem, const TSharedPtr<FConstraintListItem>& /*InItem*/);

/** Row widget for the constraints list: drag handle, the constraint relationship (SClickableConstraintRelationship), key status and a delete button. */
class SConstraintListRow : public STableRow<TSharedPtr<FConstraintListItem>>
{
public:

	SLATE_BEGIN_ARGS(SConstraintListRow) {}
		SLATE_EVENT(FOnCanAcceptDrop, OnCanAcceptDrop)
		SLATE_EVENT(FOnAcceptDrop, OnAcceptDrop)
		SLATE_EVENT(FOnDeleteConstraintListItem, OnDeleteItem)
		
		/** Whether this row is currently selected; forwarded to the relationship widget for its background tint. */
		SLATE_ATTRIBUTE(bool, IsSelected)

		SLATE_NAMED_SLOT(FArguments, ButtonArea)
	SLATE_END_ARGS()

	void Construct(
		const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTable,
		const TSharedPtr<FConstraintListItem>& InItem, const TSharedPtr<FConstraintsListViewModel>& InViewModel,
		const TSharedPtr<FConstraintsViewportSelectionViewModel>& InViewportSelectionViewModel
		);

private:

	/** The item this row displays. */
	TSharedPtr<FConstraintListItem> Item;
	TSharedPtr<FConstraintsListViewModel> ViewModel;

	/** Selects the constraint's targets in the viewport; forwarded to the relationship widget, whose labels do so when clicked. */
	TSharedPtr<FConstraintsViewportSelectionViewModel> ViewportSelectionViewModel;

	/** Whether this row is selected; forwarded to the relationship widget. */
	TAttribute<bool> IsSelected;

	/** Fired when the delete button is pressed. */
	FOnDeleteConstraintListItem OnDeleteItem;

	/** Builds the row content: drag handle, constraint relationship, key status and delete button. */
	TSharedRef<SWidget> MakeRowContent(const FArguments& InArgs);
	TSharedRef<SWidget> CreateButtonArea(const FArguments& InArgs);

	/** Row background brush; switches to a blue outline when the row is selected. */
	const FSlateBrush* GetRowBackgroundBrush() const;

	/** Forwards the delete request for this row's item. */
	FReply OnDeleteClicked();
	
};
}
