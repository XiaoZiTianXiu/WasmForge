// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Editor/Constraints/ViewModels/List/ConstraintListItem.h"
#include "Internationalization/Text.h"
#include "Misc/Attribute.h"
#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

namespace UE::ControlRigEditor
{
class FConstraintsViewportSelectionViewModel;

/**
 * Visual summary of a constraint (type icon, child label, an arrow, parent label) whose child and parent labels are
 * clickable: clicking one selects that actor in the viewport. 
 * 
 * Mirrors SConstraintRelationship, which is the static (non-interactive) variant used where viewport selection is not wanted.
 */
class SClickableConstraintRelationship : public SCompoundWidget
{
public:

	SLATE_BEGIN_ARGS(SClickableConstraintRelationship) {}
		/** Whether the row hosting this widget is currently selected; drives the background tint. */
		SLATE_ATTRIBUTE(bool, IsSelected)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedPtr<FConstraintListItem>& InItem, const TSharedPtr<FConstraintsViewportSelectionViewModel>& InViewportSelectionViewModel);

private:

	/** The item this widget describes. */
	TSharedPtr<FConstraintListItem> Item;

	/** Used to select the child / parent actor in the viewport when its label is clicked. */
	TSharedPtr<FConstraintsViewportSelectionViewModel> ViewportSelectionViewModel;

	/** Whether the hosting row is selected. */
	TAttribute<bool> IsSelected;

	/** Live text accessors for the constraint's child and parent labels. */
	FText GetChildLabelText() const;
	FText GetParentLabelText() const;

	/** Tooltips for the child / parent labels: how clicking selects the target, plus the shift-to-add hint. */
	FText GetChildLabelTooltip() const;
	FText GetParentLabelTooltip() const;

	/** Selects the child / parent actor in the viewport (bound to the corresponding label's click). */
	void SelectChildInViewport() const;
	void SelectParentInViewport() const;

	/** Background brush for the relationship box, based on the constraint's active state and the row's selection. */
	const FSlateBrush* GetBackgroundBrush() const;
	FText GetToolTipText() const;
};
}
