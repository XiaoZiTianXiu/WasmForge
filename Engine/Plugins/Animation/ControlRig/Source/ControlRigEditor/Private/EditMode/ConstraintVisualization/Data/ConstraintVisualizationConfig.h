// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "VisualizedConstraintParameters.h"
#include "ConstraintVisualizationConfig.generated.h"

/** Root struct for all settings affecting constraint visualization. */
USTRUCT()
struct FControlRigEditor_ConstraintVisualizationConfig
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere, Category = "Visualization")
	bool bShouldVisualize = false;
	
	/** How active constraints should be visualized */
	UPROPERTY(EditAnywhere, Category = "Constraint Visualization")
	FControlRigEditor_VisualizedConstraintParameters ActiveParameters;
	
	/** Whether to visualize inactive constraints. */
	UPROPERTY(EditAnywhere, Category = "Constraint Visualization")
	bool bShouldVisualizeInactive = false;
	/** How inactive constraints should be visualized */
	UPROPERTY(EditAnywhere, Category = "Constraint Visualization", meta=(EditCondition="bShouldVisualizeInactive"))
	FControlRigEditor_VisualizedConstraintParameters InactiveParameters;
	
	/** How highlighted constraints should be visualized */
	UPROPERTY(EditAnywhere, Category = "Constraint Visualization")
	FControlRigEditor_VisualizedConstraintParameters HighlightedParameters;
	
	FControlRigEditor_ConstraintVisualizationConfig()
	{
		const FLinearColor HighlightColor(1.f, 0.6f, 0.2f);
		HighlightedParameters.ChildColor = HighlightColor;
		HighlightedParameters.ParentColor = HighlightColor;
		HighlightedParameters.LineColor = HighlightColor;
		
		const FLinearColor InactiveColor(0.2f, 0.2f, 0.2f, 0.1f);
		InactiveParameters.ChildColor = InactiveColor;
		InactiveParameters.ParentColor = InactiveColor;
		InactiveParameters.LineColor = InactiveColor;
		InactiveParameters.ParentDotSize = 4.f;
		InactiveParameters.ChildDotSize = 4.f;
	}
};

namespace UE::ControlRigEditor
{
using FConstraintVisualizationConfig = FControlRigEditor_ConstraintVisualizationConfig;
}