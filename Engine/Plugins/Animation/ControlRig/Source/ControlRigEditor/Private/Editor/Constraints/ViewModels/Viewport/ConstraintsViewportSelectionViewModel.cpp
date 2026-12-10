// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConstraintsViewportSelectionViewModel.h"

#include "Components/SceneComponent.h"
#include "ControlRig.h"
#include "Constraints/ControlRigTransformableHandle.h"
#include "EditMode/ControlRigEditMode.h"
#include "Editor.h"
#include "Editor/Constraints/ViewModels/List/ConstraintsListViewModel.h"
#include "GameFramework/Actor.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyController.h"
#include "ScopedTransaction.h"
#include "Transform/TransformConstraint.h"
#include "Transform/TransformableHandle.h"

#define LOCTEXT_NAMESPACE "ConstraintsViewportSelectionViewModel"

namespace UE::ControlRigEditor
{
namespace ViewportSelectionDetail
{
/**
 * Selects the control InHandle points at through the rig hierarchy. Adds to the rig's current selection when
 * bAddToSelection, otherwise replaces it. Returns false (so the caller can fall back to actor selection) when InHandle
 * is not a control handle or its control rig is unresolved.
 */
static bool SelectControlForHandle(const UTransformableHandle* InHandle, bool bAddToSelection)
{
	const UTransformableControlHandle* ControlHandle = Cast<UTransformableControlHandle>(InHandle);
	UControlRig* ControlRig = ControlHandle ? ControlHandle->ControlRig.Get() : nullptr;
	URigHierarchy* Hierarchy = ControlRig ? ControlRig->GetHierarchy() : nullptr;
	URigHierarchyController* Controller = Hierarchy ? Hierarchy->GetController() : nullptr;
	if (!Controller)
	{
		return false;
	}

	const FRigElementKey ControlKey(ControlHandle->ControlName, ERigElementType::Control);
	constexpr bool bSelect = true;
	Controller->SelectElement(ControlKey, bSelect, /*bClearSelection*/!bAddToSelection);
	return true;
}

/** Selects the actor owning the component InHandle points at. Adds to the viewport selection when bAddToSelection, otherwise replaces it. */
static void SelectActorForHandle(const UTransformableHandle* InHandle, bool bAddToSelection)
{
	const USceneComponent* Component = Cast<USceneComponent>(InHandle->GetTarget().Get());
	AActor* Owner = Component ? Component->GetOwner() : nullptr;
	if (!Owner || !GEditor)
	{
		return;
	}

	constexpr bool bInSelected = true, bNotify = true, bSelectEvenIfHidden = true;
	GEditor->SelectActor(Owner, bInSelected, bNotify, bSelectEvenIfHidden);
}

/**
 * Selects the target InHandle points at, adding to (bAddToSelection) or replacing the current selection. Control rig
 * controls are not actors, so they are selected through the rig hierarchy; any other handle resolves to a scene
 * component whose owning actor is selected. Callers own the transaction, so selecting several targets is one undo step.
 */
static void SelectHandleTargetInViewport(FControlRigEditMode& InEditMode, const UTransformableHandle* InHandle, bool bAddToSelection)
{
	if (!bAddToSelection)
	{
		constexpr bool bNoteSelectionChange = false, bDeselectBSPSurfs = true;
		GEditor->SelectNone(bNoteSelectionChange, bDeselectBSPSurfs);
		// Control rig controls are not affected by SelectNone
		InEditMode.ClearRigElementSelection(FControlRigEditMode::ValidControlTypeMask());
	}

	if (!InHandle || SelectControlForHandle(InHandle, bAddToSelection))
	{
		return;
	}

	SelectActorForHandle(InHandle, bAddToSelection);
}
}

FConstraintsViewportSelectionViewModel::FConstraintsViewportSelectionViewModel(
	FControlRigEditMode& InEditMode,
	const TSharedRef<FConstraintsListViewModel>& InListViewModel
	)
	: EditMode(InEditMode)
	, ListViewModel(InListViewModel)
{
	ListViewModel->OnSelectionChanged().AddRaw(this, &FConstraintsViewportSelectionViewModel::OnListSelectionChanged);
}

FConstraintsViewportSelectionViewModel::~FConstraintsViewportSelectionViewModel()
{
	ListViewModel->OnSelectionChanged().RemoveAll(this);
}

void FConstraintsViewportSelectionViewModel::SelectChildInViewport(UTickableConstraint* InConstraint, bool bAddToSelection) const
{
	const FScopedTransaction Transaction(LOCTEXT("SelectConstraint", "Select Constraint"));

	const UTickableTransformConstraint* Constraint = Cast<UTickableTransformConstraint>(InConstraint);
	ViewportSelectionDetail::SelectHandleTargetInViewport(EditMode, Constraint ? Constraint->ChildTRSHandle : nullptr, bAddToSelection);
}

void FConstraintsViewportSelectionViewModel::SelectChildrenInViewport(TConstArrayView<TWeakObjectPtr<UTickableConstraint>> InConstraints) const
{
	if (InConstraints.IsEmpty())
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("SelectConstraintChildren", "Select Constraint Children"));

	// The first child replaces whatever was selected; the rest join it, so every child ends up selected together.
	bool bAddToSelection = false;
	for (const TWeakObjectPtr<UTickableConstraint>& Constraint : InConstraints)
	{
		const UTickableTransformConstraint* TransformConstraint = Cast<UTickableTransformConstraint>(Constraint.Get());
		ViewportSelectionDetail::SelectHandleTargetInViewport(EditMode, TransformConstraint ? TransformConstraint->ChildTRSHandle : nullptr, bAddToSelection);
		bAddToSelection = true;
	}
}

void FConstraintsViewportSelectionViewModel::SelectParentInViewport(UTickableConstraint* InConstraint, bool bAddToSelection) const
{
	const FScopedTransaction Transaction(LOCTEXT("SelectConstraint", "Select Constraint"));

	const UTickableTransformConstraint* Constraint = Cast<UTickableTransformConstraint>(InConstraint);
	ViewportSelectionDetail::SelectHandleTargetInViewport(EditMode, Constraint ? Constraint->ParentTRSHandle : nullptr, bAddToSelection);
}

void FConstraintsViewportSelectionViewModel::OnListSelectionChanged(TConstArrayView<TWeakObjectPtr<UTickableConstraint>> InSelectedConstraints)
{
	if (InSelectedConstraints.IsEmpty())
	{
		return;
	}

	SelectChildrenInViewport(InSelectedConstraints);
}
}

#undef LOCTEXT_NAMESPACE
