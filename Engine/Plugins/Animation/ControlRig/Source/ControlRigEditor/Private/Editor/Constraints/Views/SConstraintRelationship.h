// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Internationalization/Text.h"
#include "Misc/Attribute.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class UTickableConstraint;

namespace UE::ControlRigEditor
{
/** Visual summary of a constraint: type icon, child (constrained) label, an arrow, and the parent (constraining) label. */
class SConstraintRelationship : public SCompoundWidget
{
public:

	SLATE_BEGIN_ARGS(SConstraintRelationship) {}
		/** The constraint this widget summarizes. */
		SLATE_ARGUMENT(UTickableConstraint*, Constraint)
		/** Whether the constraint is currently active; drives the background tint. */
		SLATE_ATTRIBUTE(bool, IsActive)
		/** Whether the row hosting this widget is currently selected; drives the background tint. */
		SLATE_ATTRIBUTE(bool, IsSelected)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:

	/** The constraint this widget describes. */
	TWeakObjectPtr<UTickableConstraint> Constraint;

	/** Whether the constraint is active. */
	TAttribute<bool> IsActive;

	/** Whether the hosting row is selected. */
	TAttribute<bool> IsSelected;

	/** Live text accessors for the constraint's child and parent labels. */
	FText GetChildLabelText() const;
	FText GetParentLabelText() const;

	/** Background brush for the relationship box, based on the constraint's active state and the row's selection. */
	const FSlateBrush* GetBackgroundBrush() const;
	FText GetToolTipText() const;
};
}
