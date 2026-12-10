// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Expressions/Procedural/TG_Expression_Transform.h"
#include "FxMat/MaterialManager.h"
#include "Transform/Expressions/T_Transform.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TG_Expression_Transform)

void UTG_Expression_Transform::Evaluate(FTG_EvaluationContext* InContext)
{
	Super::Evaluate(InContext);


	auto DesiredDescriptor = Output.Descriptor;
	FVector2f Spacing = {0, 0};

	FVector2f OutCoverage = Coverage;
	FVector2f OutOffset = Offset;

	// hide debug grid when exporting
	float ShowDebugGridValue = ShowDebugGrid;
	if (InContext->Cycle->GetDetails().bExporting)
	{
		ShowDebugGridValue = 0.0f;
	}
	
	T_Transform::TransformParameter XformParam{
		.Coverage = OutCoverage,
		.Translation = OutOffset,
		.Pivot = Pivot,
		.RotationXY = Rotation * (PI / 180.0f),
		.Scale = Repeat
	};

	T_Transform::CellParameter CellParam{
		.Zoom = Zoom * 0.01f,
		.StretchToFit = StretchToFit,
		.Spacing = Spacing,
		.Stagger = {(StaggerOffset * StaggerHorizontally), (StaggerOffset * (1 - StaggerHorizontally))},
		.Stride = Stride,
	};

	T_Transform::ColorParameter ColorParam{
		.FillColor = FillColor,
		.WrapFilterMode = WrapMode,
		.MirrorX = MirrorX,
		.MirrorY = MirrorY,
		.ShowDebugGrid = ShowDebugGridValue
	};
	
	Output = T_Transform::Create(InContext->Cycle, DesiredDescriptor, Input, XformParam, CellParam, ColorParam, InContext->TargetId);
}

