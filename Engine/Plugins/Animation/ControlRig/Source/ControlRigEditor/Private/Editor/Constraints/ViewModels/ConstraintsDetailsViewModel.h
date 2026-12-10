// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Internationalization/Text.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/WeakObjectPtr.h"

class UObject;
class UTickableTransformConstraint;

namespace UE::ControlRigEditor
{
class FConstraintCreationViewModel;

/**
 * Authority for the objects shown in the options details view. The view has two purposes:
 * - editing the constraints currently selected in the list, or
 * - configuring the defaults used when creating a new constraint (when nothing is selected).
 */
class FConstraintsDetailsViewModel : public FNoncopyable
{
public:

	FConstraintsDetailsViewModel(const TSharedRef<FConstraintCreationViewModel>& InCreationViewModel);
	~FConstraintsDetailsViewModel();

	/** @return The objects the details view should display: the edited constraints, or the creation options object when none are edited. */
	TArray<UObject*> GetDetailsViewObjects() const;

	/** @return Broadcast when the list of objects returned by GetDetailsViewObjects changes. */
	FSimpleMulticastDelegate& OnDetailsViewObjectsChanged() { return OnDetailsViewObjectsChangedDelegate; }

	/** Adds a constraint to the set being edited (no-op if already present) and notifies listeners. */
	void AddEditedConstraint(UTickableTransformConstraint* InConstraint);
	/** Clears the set of edited constraints, reverting the details view to the creation options; notifies listeners if the set was non-empty. */
	void ClearEditedConstraints();

	/** @return true while one or more constraints selected in the list are being edited (rather than the creation defaults). */
	bool IsEditingSelectedObjects() const;

	/** @return true if the edited constraints can be edited together, i.e. they all share the same class. Always true when not editing selected objects. */
	bool HasCompatibleEditedObjects() const;
	/** @return Message explaining that constraints of different types cannot be multi-edited, shown in place of the details view. */
	FText GetIncompatibleEditedObjectsText() const;

private:

	/** The constraints selected in the list that are being edited. Empty means the details view shows the creation options. */
	TArray<TWeakObjectPtr<UTickableTransformConstraint>> EditedConstraints;

	/** Supplies the creation options object shown when nothing is being edited, and signals when that object changes. */
	const TSharedRef<FConstraintCreationViewModel> CreationViewModel;

	/** Broadcast when GetDetailsViewObjects would return a different result. */
	FSimpleMulticastDelegate OnDetailsViewObjectsChangedDelegate;

	/** Reverts to the creation options object (the constraint type may have changed) and notifies listeners. */
	void OnCreationOptionsRefreshed();
};
}
