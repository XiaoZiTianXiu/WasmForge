// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditMode/ConstraintVisualization/Views/ConstraintVisualizationUtils.h"

#include "ConstraintsManager.h"
#include "EditMode/ConstraintVisualization/ConstraintVisualizationHitProxy.h"
#include "EditMode/ConstraintVisualization/Models/ConstraintVisualizationModel.h"
#include "EditMode/ControlRigEditModeSettings.h"
#include "SceneManagement.h"
#include "Transform/TransformConstraint.h"

namespace UE::ControlRigEditor::ConstraintVisualizationUtils::Detail
{
template<typename TProcess>
concept CConstraintProcessable = std::is_invocable_v<TProcess, UTickableTransformConstraint*>;

template<CConstraintProcessable TProcess>
void ForEachActiveConstraint(const FConstraintVisualizationModel& InModel, TProcess&& InProcess)
{
	for (const TWeakObjectPtr<UTickableConstraint>& ConstraintPtr : InModel.GetVisualizedConstraints())
	{
		UTickableTransformConstraint* Constraint = Cast<UTickableTransformConstraint>(ConstraintPtr.Get());
		if (Constraint && Constraint->IsValid() 
			&& !InModel.IsConstraintHighlighted(Constraint) && Constraint->IsFullyActive())
		{
			InProcess(Constraint);
		}
	}
}

template<CConstraintProcessable TProcess>
void ForEachInactiveConstraint(const FConstraintVisualizationModel& InModel, TProcess&& InProcess)
{
	for (const TWeakObjectPtr<UTickableConstraint>& ConstraintPtr : InModel.GetVisualizedConstraints())
	{
		UTickableTransformConstraint* Constraint = Cast<UTickableTransformConstraint>(ConstraintPtr.Get());
		if (Constraint && Constraint->IsValid() 
			&& !InModel.IsConstraintHighlighted(Constraint) && !Constraint->IsFullyActive())
		{
			InProcess(Constraint);
		}
	}
}

template<CConstraintProcessable TProcess>
void ForEachHighlightedConstraint(const FConstraintVisualizationModel& InModel, TProcess&& InProcess)
{
	for (const TWeakObjectPtr<UTickableConstraint>& ConstraintPtr : InModel.GetHighlightedConstraints())
	{
		UTickableTransformConstraint* Constraint = Cast<UTickableTransformConstraint>(ConstraintPtr.Get());
		if (Constraint && Constraint->IsValid())
		{
			InProcess(Constraint);
		}
	}
}

class FScopedHitProxy
{
	FPrimitiveDrawInterface& PDI;
public:
	
	FScopedHitProxy(UTickableTransformConstraint& InConstraint, FPrimitiveDrawInterface& InPDI)
		: PDI(InPDI)
	{
		if (PDI.IsHitTesting()) // Avoid allocations when we're not hit-testing
		{
			PDI.SetHitProxy(new HConstraintVisualizationProxy(&InConstraint));
		}
	}
	
	~FScopedHitProxy()
	{
		if (PDI.IsHitTesting())
		{
			PDI.SetHitProxy(nullptr);
		}
	}
};

static void DrawConstraint(UTickableTransformConstraint& InConstraint, const FVisualizedConstraintParameters& InParameters, FPrimitiveDrawInterface& PDI)
{
	const FVector ParentLocation = InConstraint.GetParentGlobalTransform().GetLocation();
	const FVector ChildLocation = InConstraint.GetChildGlobalTransform().GetLocation();

	// The hit proxy makes the dots and line clickable; it is routed back via FConstraintVisualizationView.
	const FScopedHitProxy HitProxy(InConstraint, PDI);
	PDI.DrawPoint(ParentLocation, InParameters.ParentColor, InParameters.ParentDotSize, SDPG_Foreground);
	PDI.DrawPoint(ChildLocation, InParameters.ChildColor, InParameters.ChildDotSize, SDPG_Foreground);
	
	if (InParameters.LineColor.A == 1.f)
	{
		PDI.DrawLine(ParentLocation, ChildLocation, InParameters.LineColor, SDPG_Foreground, InParameters.LineThickness);
	}
	else
	{
		PDI.DrawTranslucentLine(ParentLocation, ChildLocation, InParameters.LineColor, SDPG_Foreground, InParameters.LineThickness);
	}
}
}

namespace UE::ControlRigEditor::ConstraintVisualizationUtils
{
void DrawConstraints(FPrimitiveDrawInterface* PDI, const FConstraintVisualizationModel& InModel)
{
	if (!PDI)
	{
		return;
	}
	
	// We'll draw in a specific order so more important constraints appear on top. Priority: inactive -> active -> highlighted.
	const FConstraintVisualizationConfig& Parameters = UControlRigEditModeSettings::Get()->GetConstraintVisualizationConfig();
	if (Parameters.bShouldVisualizeInactive)
	{
		Detail::ForEachInactiveConstraint(InModel, [&Parameters, PDI](UTickableTransformConstraint* Constraint)
		{
			Detail::DrawConstraint(*Constraint, Parameters.InactiveParameters, *PDI);
		});
	}

	Detail::ForEachActiveConstraint(InModel, [&Parameters, PDI](UTickableTransformConstraint* Constraint)
	{
		Detail::DrawConstraint(*Constraint, Parameters.ActiveParameters, *PDI);
	});
	Detail::ForEachHighlightedConstraint(InModel, [&Parameters, PDI](UTickableTransformConstraint* Constraint)
	{
		Detail::DrawConstraint(*Constraint, Parameters.HighlightedParameters, *PDI);
	});
}
}
