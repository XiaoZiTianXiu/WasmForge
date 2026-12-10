// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditMode/ConstraintVisualization/Views/ConstraintVisualizationView.h"

#include "EditMode/ConstraintVisualization/ConstraintVisualizationHitProxy.h"
#include "EditMode/ConstraintVisualization/Models/ConstraintVisualizationModel.h"

#include "ConstraintsManager.h"
#include "EditorViewportClient.h"

IMPLEMENT_HIT_PROXY(HConstraintVisualizationProxy, HHitProxy)

namespace UE::ControlRigEditor
{
FConstraintVisualizationView::FConstraintVisualizationView(FConstraintVisualizationModel& InModel)
	: Model(InModel)
{}

bool FConstraintVisualizationView::HandleClick(FEditorViewportClient* InViewportClient, HHitProxy* InHitProxy, const FViewportClick& InClick)
{
	const HConstraintVisualizationProxy* ConstraintProxy = HitProxyCast<HConstraintVisualizationProxy>(InHitProxy);
	if (!ConstraintProxy)
	{
		return false;
	}

	// A plain click highlights only the clicked constraint; shift-click adds to the current highlight set.
	if (!InClick.IsShiftDown())
	{
		Model.ClearHighlightedConstraints();
	}

	UTickableConstraint* Constraint = ConstraintProxy->Constraint.Get();
	const bool bIsHighlighted = Model.IsConstraintHighlighted(Constraint);
	Model.SetConstraintHighlighted(Constraint, !bIsHighlighted);
	
	OnConstraintClickedEvent.Broadcast();
	return true;
}
}
