// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosVDSolverDataSelection.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosVDSolverDataSelection)

void FChaosVDSolverDataSelectionHandle::SetOwner(const TSharedPtr<FChaosVDSolverDataSelection>& InOwner)
{
	Owner = InOwner;
}

bool FChaosVDSolverDataSelectionHandle::IsSelected()
{
	if (TSharedPtr<FChaosVDSolverDataSelection> OwnerPtr = Owner.Pin())
	{
		return OwnerPtr->IsSelectionHandleSelected(AsShared());
	}

	return false;
}

bool FChaosVDSolverDataSelectionHandle::IsValid() const
{
	return SelectedDataStruct.IsValid() && SelectedDataStruct->IsValid();
}

void FChaosVDSolverDataSelection::SelectData(const TSharedPtr<FChaosVDSolverDataSelectionHandle>& InSelectionHandle)
{
	CurrentSelectedSolverDataHandle = InSelectionHandle;

	SolverDataSelectionChangeDelegate.Broadcast(CurrentSelectedSolverDataHandle);
}

bool FChaosVDSolverDataSelection::IsSelectionHandleSelected(const TSharedPtr<FChaosVDSolverDataSelectionHandle>& InSelectionHandle) const
{
	const bool bBothHandlesAreValid = CurrentSelectedSolverDataHandle && InSelectionHandle;

	if (!bBothHandlesAreValid)
	{
		return false;
	}

	return (*CurrentSelectedSolverDataHandle) == (*InSelectionHandle);
}
