// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditMode/ConstraintVisualization/Models/ConstraintVisualizationModel.h"

#include "ConstraintsManager.h"

namespace UE::ControlRigEditor
{
void FConstraintVisualizationModel::AddVisualizedConstraint(UTickableConstraint* InConstraint)
{
	if (InConstraint)
	{
		VisualizedConstraints.AddUnique(InConstraint);
	}
}

void FConstraintVisualizationModel::RemoveVisualizedConstraint(UTickableConstraint* InConstraint)
{
	VisualizedConstraints.Remove(InConstraint);

	if (HighlightedConstraints.Remove(InConstraint) > 0)
	{
		OnHighlightedItemsChangedDelegate.Broadcast();
	}
}

void FConstraintVisualizationModel::ClearVisualizedConstraints()
{
	VisualizedConstraints.Reset();

	const bool bHadHighlights = !HighlightedConstraints.IsEmpty();
	HighlightedConstraints.Reset();
	if (bHadHighlights)
	{
		OnHighlightedItemsChangedDelegate.Broadcast();
	}
}

void FConstraintVisualizationModel::SetConstraintHighlighted(UTickableConstraint* InConstraint, bool bHighlighted)
{
	if (!InConstraint)
	{
		return;
	}

	const int32 PreviousNum = HighlightedConstraints.Num();
	if (bHighlighted)
	{
		HighlightedConstraints.AddUnique(InConstraint);
	}
	else
	{
		HighlightedConstraints.Remove(InConstraint);
	}

	if (HighlightedConstraints.Num() != PreviousNum)
	{
		OnHighlightedItemsChangedDelegate.Broadcast();
	}
}

bool FConstraintVisualizationModel::IsConstraintHighlighted(UTickableConstraint* InConstraint) const
{
	return HighlightedConstraints.Contains(InConstraint);
}

void FConstraintVisualizationModel::ClearHighlightedConstraints()
{
	if (HighlightedConstraints.IsEmpty())
	{
		return;
	}

	HighlightedConstraints.Reset();
	OnHighlightedItemsChangedDelegate.Broadcast();
}
}
