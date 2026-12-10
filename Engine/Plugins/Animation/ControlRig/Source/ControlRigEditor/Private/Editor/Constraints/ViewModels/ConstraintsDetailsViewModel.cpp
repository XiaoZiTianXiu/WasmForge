// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConstraintsDetailsViewModel.h"

#include "Creation/ConstraintCreationViewModel.h"
#include "Transform/TransformConstraint.h"

#define LOCTEXT_NAMESPACE "ConstraintsDetailsViewModel"

namespace UE::ControlRigEditor
{
FConstraintsDetailsViewModel::FConstraintsDetailsViewModel(const TSharedRef<FConstraintCreationViewModel>& InCreationViewModel)
	: CreationViewModel(InCreationViewModel)
{
	CreationViewModel->OnRefreshConstraintOptionsObject().AddRaw(this, &FConstraintsDetailsViewModel::OnCreationOptionsRefreshed);
}

FConstraintsDetailsViewModel::~FConstraintsDetailsViewModel()
{
	CreationViewModel->OnRefreshConstraintOptionsObject().RemoveAll(this);
}

TArray<UObject*> FConstraintsDetailsViewModel::GetDetailsViewObjects() const
{
	TArray<UObject*> Objects;
	for (const TWeakObjectPtr<UTickableTransformConstraint>& Constraint : EditedConstraints)
	{
		if (Constraint.IsValid())
		{
			Objects.Add(Constraint.Get());
		}
	}

	if (Objects.IsEmpty())
	{
		Objects.Add(CreationViewModel->GetConstraintOptionsObject());
	}
	return Objects;
}

void FConstraintsDetailsViewModel::AddEditedConstraint(UTickableTransformConstraint* InConstraint)
{
	if (!InConstraint || EditedConstraints.Contains(InConstraint))
	{
		return;
	}

	EditedConstraints.Emplace(InConstraint);
	OnDetailsViewObjectsChangedDelegate.Broadcast();
}

void FConstraintsDetailsViewModel::ClearEditedConstraints()
{
	if (EditedConstraints.IsEmpty())
	{
		return;
	}

	EditedConstraints.Reset();
	OnDetailsViewObjectsChangedDelegate.Broadcast();
}

bool FConstraintsDetailsViewModel::IsEditingSelectedObjects() const
{
	return EditedConstraints.ContainsByPredicate([](const TWeakObjectPtr<UTickableTransformConstraint>& InConstraint)
	{
		return InConstraint.IsValid();
	});
}

bool FConstraintsDetailsViewModel::HasCompatibleEditedObjects() const
{
	const UClass* SharedClass = nullptr;
	for (const TWeakObjectPtr<UTickableTransformConstraint>& Constraint : EditedConstraints)
	{
		if (!Constraint.IsValid())
		{
			continue;
		}

		if (!SharedClass)
		{
			SharedClass = Constraint->GetClass();
		}
		else if (SharedClass != Constraint->GetClass())
		{
			return false;
		}
	}
	return true;
}

FText FConstraintsDetailsViewModel::GetIncompatibleEditedObjectsText() const
{
	return LOCTEXT("IncompatibleEditedObjects",
		"The selected constraints are of different types.\n\nEditing several constraints at once is only possible when they are all the same type. "
		"Select constraints of a single type to edit them together.");
}

void FConstraintsDetailsViewModel::OnCreationOptionsRefreshed()
{
	// The constraint type (and therefore the creation options object) may have changed, so re-read even if nothing was edited.
	EditedConstraints.Reset();
	OnDetailsViewObjectsChangedDelegate.Broadcast();
}
}

#undef LOCTEXT_NAMESPACE
