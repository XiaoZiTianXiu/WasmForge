// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/WeakObjectPtr.h"

class FControlRigEditMode;
class UTickableConstraint;

namespace UE::ControlRigEditor
{
class FConstraintsListViewModel;

/**
 * Selects a constraint's targets in the level editor viewport, and mirrors the constraints selection into it: selecting
 * a constraint - from a list row or by clicking its viewport visualization - selects that constraint's child, ready to
 * be animated.
 */
class FConstraintsViewportSelectionViewModel : public FNoncopyable
{
public:

	FConstraintsViewportSelectionViewModel(FControlRigEditMode& InEditMode UE_LIFETIMEBOUND, const TSharedRef<FConstraintsListViewModel>& InListViewModel);
	~FConstraintsViewportSelectionViewModel();

	/** Selects the constraint's child (constrained) target in the viewport. Adds to the selection if bAddToSelection, otherwise replaces it. */
	void SelectChildInViewport(UTickableConstraint* InConstraint, bool bAddToSelection = false) const;
	/** Replaces the viewport selection with the children (constrained targets) of InConstraints, as a single undo step. */
	void SelectChildrenInViewport(TConstArrayView<TWeakObjectPtr<UTickableConstraint>> InConstraints) const;
	/** Selects the constraint's parent (constraining) target in the viewport. Adds to the selection if bAddToSelection, otherwise replaces it. */
	void SelectParentInViewport(UTickableConstraint* InConstraint, bool bAddToSelection = false) const;

private:

	/** The edit mode that owns this UI. Used to clear the rig control selection, which no viewport selection call touches. */
	FControlRigEditMode& EditMode;

	/** The constraints selection this follows. */
	const TSharedRef<FConstraintsListViewModel> ListViewModel;

	/**
	 * Selects the constraints' children in the viewport. An empty selection leaves the viewport untouched: it is shared
	 * UI, so deselecting a constraint should not throw away a selection the user made there.
	 */
	void OnListSelectionChanged(TConstArrayView<TWeakObjectPtr<UTickableConstraint>> InSelectedConstraints);
};
}
