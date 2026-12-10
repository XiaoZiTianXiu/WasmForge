// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Color.h"
#include "VisualizedConstraintParameters.generated.h"

/** User-configurable appearance of the in-viewport constraint visualization (dots on parent / child joined by a line). */
USTRUCT()
struct FControlRigEditor_VisualizedConstraintParameters
{
	GENERATED_BODY()

	/** Size of the dot drawn at the constraint's parent. */
	UPROPERTY(EditAnywhere, Category = "Constraint Visualization")
	float ParentDotSize = 12.f;

	/** Size of the dot drawn at the constraint's child. */
	UPROPERTY(EditAnywhere, Category = "Constraint Visualization")
	float ChildDotSize = 12.f;

	/** Thickness of the line joining the parent and child. */
	UPROPERTY(EditAnywhere, Category = "Constraint Visualization")
	float LineThickness = 2.f;

	/** Color of the dot drawn at the constraint's parent. */
	UPROPERTY(EditAnywhere, Category = "Constraint Visualization")
	FLinearColor ParentColor = FLinearColor(0.2f, 0.6f, 1.f);

	/** Color of the dot drawn at the constraint's child. */
	UPROPERTY(EditAnywhere, Category = "Constraint Visualization")
	FLinearColor ChildColor = FLinearColor(0.2f, 0.6f, 1.f);

	/** Color of the joining line when the constraint is not highlighted. */
	UPROPERTY(EditAnywhere, Category = "Constraint Visualization")
	FLinearColor LineColor = FLinearColor::White;
};

namespace UE::ControlRigEditor
{
using FVisualizedConstraintParameters = FControlRigEditor_VisualizedConstraintParameters;
}
