// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MultiScaleTangentMirrorOp.h"

#include "Algo/MaxElement.h"
#include "CurveEditor.h"

namespace UE::CurveEditorTools
{
namespace MultiScaleMirrorDetail
{
static double GetAxisComponent(EAxis::Type InAxis, const FVector2D& InVector)
{
	return InAxis == EAxis::X ? InVector.X : InVector.Y;
}

static double GetAxisComponent(EAxis::Type InAxis, const FKeyPosition& InKeyPosition)
{
	return InAxis == EAxis::X ? InKeyPosition.InputValue : InKeyPosition.OutputValue;
}

/** 
 * Picks the key position farthest from InPivotValue on InAxis. That distance is non-zero whenever any key sits off the pivot,
 * which keeps the solver's denominator (StartY - MiddlePointY) non-zero. 
 */
static double GetEdgeStartValue(EAxis::Type InAxis, double InPivotValue, TConstArrayView<FKeyPosition> InKeyPositions)
{
	double BestValue = InPivotValue;
	double BestDistance = 0.0;
	for (const FKeyPosition& KeyPosition : InKeyPositions)
	{
		const double Value = GetAxisComponent(InAxis, KeyPosition);
		const double Distance = FMath::Abs(Value - InPivotValue);
		if (Distance > BestDistance)
		{
			BestDistance = Distance;
			BestValue = Value;
		}
	}
	return BestValue;
}
}

FMultiScaleTangentsMirrorOp::FMultiScaleTangentsMirrorOp(EAxis::Type InAxis)
	: Axis(InAxis)
{
}

bool FMultiScaleTangentsMirrorOp::AddCurve(
	const FCurveEditor& InCurveEditor,
	const FCurveModelID& InCurveId,
	TConstArrayView<FKeyHandle> InKeys,
	TConstArrayView<FKeyPosition> InKeyPositions,
	const FVector2D& InPivot
	)
{
	using namespace MultiScaleMirrorDetail;

	const double PivotValue = GetAxisComponent(Axis, InPivot);
	const double EdgeStartValue = GetEdgeStartValue(Axis, PivotValue, InKeyPositions);
	if (EdgeStartValue == PivotValue)
	{
		// All keys are at the pivot on this axis - alpha would divide by zero.
		return false;
	}

	CurveEditor::FTangentMirrorSolver Solver(EdgeStartValue, PivotValue);
	if (!Solver.AddTangents(InCurveEditor, InCurveId, InKeys))
	{
		return false;
	}

	CurveMirrorData.Emplace(PivotValue, EdgeStartValue, MoveTemp(Solver));
	return true;
}

void FMultiScaleTangentsMirrorOp::OnScale(double InPercentChanged, const FCurveEditor& InCurveEditor)
{
	for (FCurveMirrorData& Data : CurveMirrorData)
	{
		const double NewEdgePos = Data.PivotValue + (Data.EdgeStartValue - Data.PivotValue) * InPercentChanged;
		Data.Solver.OnMoveEdge(InCurveEditor, NewEdgePos);
	}
}
}
