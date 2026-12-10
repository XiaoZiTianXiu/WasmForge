// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditMode/ConstraintVisualization/Models/AutoVisualizeConstraintsModel.h"

#include "EditMode/ConstraintVisualization/Models/ConstraintVisualizationModel.h"
#include "Editor/Constraints/ConstraintsUtils.h"

#include "ConstraintsManager.h"
#include "EditMode/ControlRigEditModeSettings.h"
#include "Misc/CoreDelegates.h"
#include "Transform/TransformConstraint.h"

namespace UE::ControlRigEditor
{
FAutoVisualizeConstraintsModel::FAutoVisualizeConstraintsModel(FConstraintVisualizationModel& InModel)
	: Model(InModel)
{
	FConstraintsManagerController::GetNotifyDelegate().AddRaw(this, &FAutoVisualizeConstraintsModel::OnConstraintsManagerNotify);
	RequestRefreshAllConstraintsAtEndOfFrame();
	
	UControlRigEditModeSettings::OnSettingsChange.AddRaw(this, &FAutoVisualizeConstraintsModel::OnSettingChanged);
}

FAutoVisualizeConstraintsModel::~FAutoVisualizeConstraintsModel()
{
	FConstraintsManagerController::GetNotifyDelegate().RemoveAll(this);
	FCoreDelegates::OnEndFrame.RemoveAll(this);
	UControlRigEditModeSettings::OnSettingsChange.RemoveAll(this);
}

bool FAutoVisualizeConstraintsModel::ShouldVisualize() const
{
	return UControlRigEditModeSettings::Get()->GetConstraintVisualizationConfig().bShouldVisualize;
}

void FAutoVisualizeConstraintsModel::OnConstraintsManagerNotify(EConstraintsManagerNotifyType InNotifyType, UObject* InObject)
{
	if (!ShouldVisualize())
	{
		Model.ClearVisualizedConstraints();
		return;
	}

	switch (InNotifyType)
	{
	case EConstraintsManagerNotifyType::ConstraintAdded:
		if (UTickableTransformConstraint* Constraint = Cast<UTickableTransformConstraint>(InObject))
		{
			Model.AddVisualizedConstraint(Constraint);
		}
		break;
	case EConstraintsManagerNotifyType::ConstraintRemoved:
	case EConstraintsManagerNotifyType::ConstraintRemovedWithCompensation:
		if (UTickableConstraint* Constraint = Cast<UTickableConstraint>(InObject))
		{
			Model.RemoveVisualizedConstraint(Constraint);
		}
		break;
	case EConstraintsManagerNotifyType::ManagerUpdated:
	case EConstraintsManagerNotifyType::GraphUpdated:
		RequestRefreshAllConstraintsAtEndOfFrame();
		break;
	default:
		break;
	}
}

void FAutoVisualizeConstraintsModel::RequestRefreshAllConstraintsAtEndOfFrame()
{
	// Coalesce repeated requests (e.g. a burst of constraint notifications) into a single end-of-frame rebuild.
	if (bRefreshRequested)
	{
		return;
	}

	bRefreshRequested = true;
	FCoreDelegates::OnEndFrame.AddRaw(this, &FAutoVisualizeConstraintsModel::RefreshAllConstraints);
}

void FAutoVisualizeConstraintsModel::RefreshAllConstraints()
{
	FCoreDelegates::OnEndFrame.RemoveAll(this);
	bRefreshRequested = false;

	Model.ClearVisualizedConstraints();
	if (!ShouldVisualize())
	{
		return;
	}

	UWorld* World = ConstraintsUtils::GetCurrentWorld();
	if (!World)
	{
		return;
	}

	const TArray<TWeakObjectPtr<UTickableConstraint>> Constraints = FConstraintsManagerController::Get(World).GetAllConstraints();
	for (const TWeakObjectPtr<UTickableConstraint>& ConstraintPtr : Constraints)
	{
		if (UTickableTransformConstraint* Constraint = Cast<UTickableTransformConstraint>(ConstraintPtr.Get()))
		{
			Model.AddVisualizedConstraint(Constraint);
		}
	}
}
}
