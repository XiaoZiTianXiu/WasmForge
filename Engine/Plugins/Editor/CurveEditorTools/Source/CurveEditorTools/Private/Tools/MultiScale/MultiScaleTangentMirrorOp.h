// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "CurveDataAbstraction.h"
#include "CurveEditorTypes.h"
#include "HAL/Platform.h"
#include "Math/Axis.h"
#include "Math/Vector2D.h"
#include "Misc/Mirror/TangentMirrorSolver.h"

class FCurveEditor;
struct FKeyHandle;

namespace UE::CurveEditorTools
{
/**
 * Mirrors user-specified tangents while the multi scale tool scales keys along a single axis.
 *
 * Construct with the axis being scaled, then call AddCurve once per curve to capture the tangents that should be
 * interpolated. During the drag, call OnScale with the current scale percentage; the op iterates all captured curves
 * internally and updates their tangents via FTangentMirrorSolver.
 */
class FMultiScaleTangentsMirrorOp
{
public:

	explicit FMultiScaleTangentsMirrorOp(EAxis::Type InAxis);

	/**
	 * Captures user-specified tangents for InCurveId so they can be mirrored as the curve is scaled.
	 *
	 * The axis-relevant component of InPivot is used as the solver midpoint; the matching extent of InKeyPositions
	 * defines the solver's reference edge. Degenerate cases (all keys at the pivot on the active axis) are skipped.
	 *
	 * @return Whether any mirrorable tangents were captured (i.e. RCTM_User or RCTM_Break).
	 */
	bool AddCurve(
		const FCurveEditor& InCurveEditor,
		const FCurveModelID& InCurveId,
		TConstArrayView<FKeyHandle> InKeys,
		TConstArrayView<FKeyPosition> InKeyPositions,
		const FVector2D& InPivot
		);

	/**
	 * Recomputes tangents on every captured curve for the given scale percentage along the constructed axis.
	 * @param InPercentChanged 1.0 leaves tangents untouched, 0 flattens them, -1 fully mirrors them.
	 */
	void OnScale(double InPercentChanged, const FCurveEditor& InCurveEditor);

	bool IsEmpty() const { return CurveMirrorData.IsEmpty(); }

private:

	const EAxis::Type Axis;

	struct FCurveMirrorData
	{
		const double PivotValue;
		/** StartY value passed to the solver. Cached so OnScale can map a scale percentage back to an edge position. */
		const double EdgeStartValue;
		CurveEditor::FTangentMirrorSolver Solver;

		explicit FCurveMirrorData(double InPivotValue, double InEdgeStartValue, CurveEditor::FTangentMirrorSolver&& InSolver)
			: PivotValue(InPivotValue), EdgeStartValue(InEdgeStartValue), Solver(MoveTemp(InSolver))
		{}
	};
	TArray<FCurveMirrorData> CurveMirrorData;
};
}
