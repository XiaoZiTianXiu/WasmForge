// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LatticeTangentsPivotOp.h"

#include "Algo/Transform.h"
#include "CurveEditor.h"
#include "CurveModel.h"
#include "Misc/Mirror/MultiCurveMirrorUtils.h"
#include "Misc/Optional.h"
#include "Tools/Lattice/LatticeDeformer2D.h"
#include "Tools/Lattice/LatticePointMetaData.h"
#include "Tools/Lattice/Misc/LatticeUtils.h"

namespace UE::CurveEditorTools
{
namespace TangentsPivotDetail
{
// Fraction of the cell width used to offset a pivot from its key along the tangent handle.
// For the current single-cell (affine) edge drag the exact value cancels out of the recomputed slope; a fraction of the cell
// simply keeps the pivot positions well-conditioned.
static TAutoConsoleVariable<float> CVarRelValue(TEXT("CurveEditor.LatticePivotRelativeSize"), 0.01f, TEXT(""
	"Affects how much user specified tangents mirror when you drag a lattice points. "
	"Affects dragging corners the most. This is the distance of tangent handle pivot."
	"Recommended: [0.0 - 0.5]"
	));

// Below this |dInput| the key and pivot are treated as vertically aligned; clamping avoids infinite / NaN slopes when the
// dragged edge coincides with the opposite edge.
constexpr double MinTangentDeltaInput = 1.e-6;

// Slope (in absolute key space) between a deformed key and its deformed pivot. This slope is exactly the tangent value.
static double ComputeSlope(const FVector2D& InKey, const FVector2D& InPivot)
{
	const double DeltaInput = InPivot.X - InKey.X;
	const double DeltaOutput = InPivot.Y - InKey.Y;

	// Preserve the sign of DeltaInput so the tangent keeps flipping as the edge crosses the opposite one.
	const double Sign = DeltaInput < 0.0 ? -1.0 : 1.0;
	const double SafeDeltaInput = FMath::Abs(DeltaInput) < MinTangentDeltaInput ? Sign * MinTangentDeltaInput : DeltaInput;
	return DeltaOutput / SafeDeltaInput;
}

static TLatticeDeformer2D<FPivotPoint> MakeLatticeDeformerFromMirrorableTangents(
	const FPerCurveDeformer2D& InDeformer,
	const CurveEditor::FMirrorableTangentInfo& TangentInfo, const TArray<FKeyPosition>& KeyPositions)
{
	const int32 NumKeys = KeyPositions.Num();
	
	// The pivot deformer shares the per-curve deformer's cell (rectangular at drag start), so the pivots deform identically.
	const FCellVertexIndices Cell = InDeformer.GetCellIndices(0);
	const TConstArrayView<FVector2D> ControlPoints = InDeformer.GetControlPoints();
	const FVector2D BottomLeft = ControlPoints[Cell.BottomLeft];
	const FVector2D TopRight = ControlPoints[Cell.TopRight];
	const double Offset = (TopRight.X - BottomLeft.X) * CVarRelValue.GetValueOnAnyThread();
	
	// Add the key itself plus a pivot at the tip of its tangent handle(s). At rest the slope key->pivot equals the tangent.
	// RCTM_Break keeps arrive and leave independent, so it gets a pivot per tangent (arrive points backward, leave forward).
	// RCTM_User keeps arrive == leave, so it gets a single shared pivot; otherwise a non-affine (point) deform would pull the
	// two independently-deformed pivots off a common line and split the tangents.
	TArray<FPivotPoint> PointMeta;
	TArray<FVector2D> Points;
	for (int32 Index = 0; Index < NumKeys; ++Index)
	{
		const FKeyAttributes& Attributes = TangentInfo.InitialAttributes[Index];
		const FVector2D KeyPos{ KeyPositions[Index].InputValue, KeyPositions[Index].OutputValue };

		PointMeta.Add(FPivotPoint{ Index, EPointRole::Key });
		Points.Add(KeyPos);

		const bool bIsBreak = Attributes.HasTangentMode() && Attributes.GetTangentMode() == RCTM_Break;
		if (bIsBreak)
		{
			if (Attributes.HasArriveTangent())
			{
				const double Tangent = Attributes.GetArriveTangent();
				PointMeta.Add(FPivotPoint{ Index, EPointRole::ArrivePivot });
				Points.Add(KeyPos + FVector2D(-Offset, -Offset * Tangent));
			}
			if (Attributes.HasLeaveTangent())
			{
				const double Tangent = Attributes.GetLeaveTangent();
				PointMeta.Add(FPivotPoint{ Index, EPointRole::LeavePivot });
				Points.Add(KeyPos + FVector2D(Offset, Offset * Tangent));
			}
		}
		else if (Attributes.HasArriveTangent() || Attributes.HasLeaveTangent())
		{
			const double Tangent = Attributes.HasLeaveTangent() ? Attributes.GetLeaveTangent() : Attributes.GetArriveTangent();
			PointMeta.Add(FPivotPoint{ Index, EPointRole::SharedPivot });
			Points.Add(KeyPos + FVector2D(Offset, Offset * Tangent));
		}
	}
	
	TLatticeDeformer2D<FPivotPoint> PivotDeformer(1, 1, BottomLeft, TopRight);
	PivotDeformer.AddPoints_BeforeLatticeMoved(PointMeta, Points);
	return PivotDeformer;
}
}

FLatticeTangentsPivotOp::FLatticeTangentsPivotOp(
	const FCurveModelID& InCurveId, TLatticeDeformer2D<FPivotPoint>&& InPivotDeformer,
	TArray<FKeyHandle>&& InKeyHandles, TArray<FKeyAttributes>&& InAttributesToSet
	)
	: CurveId(InCurveId)
	, PivotDeformer(MoveTemp(InPivotDeformer))
	, KeyHandles(MoveTemp(InKeyHandles))
	, AttributesToSet(MoveTemp(InAttributesToSet))
{}

TOptional<FLatticeTangentsPivotOp> FLatticeTangentsPivotOp::Make(
	const FCurveModelID& InCurveId, const FPerCurveDeformer2D& InDeformer, const FCurveEditor& InCurveEditor
	)
{
	using namespace TangentsPivotDetail;

	const FCurveModel* CurveModel = InCurveEditor.FindCurve(InCurveId);
	if (InDeformer.NumCells() != 1 || !CurveModel)
	{
		return {};
	}

	// Only user-specified tangents (RCTM_User / RCTM_Break) are adjusted; reuse the shared filter to find them.
	TArray<FKeyHandle> AllCellKeys;
	const TConstArrayView<FLatticePointMetaData> CellMetaData = InDeformer.GetCellMetaData(0);
	Algo::Transform(CellMetaData, AllCellKeys, [](const FLatticePointMetaData& MetaData){ return MetaData.KeyHandle; });

	CurveEditor::FMirrorableTangentInfo TangentInfo = CurveEditor::FilterMirrorableTangents(InCurveEditor, InCurveId, AllCellKeys);
	if (!TangentInfo)
	{
		return {};
	}

	const int32 NumKeys = TangentInfo.MirrorableKeys.Num();
	TArray<FKeyPosition> KeyPositions;
	KeyPositions.SetNumUninitialized(NumKeys);
	CurveModel->GetKeyPositions(TangentInfo.MirrorableKeys, KeyPositions);
	
	TLatticeDeformer2D<FPivotPoint> PivotDeformer = MakeLatticeDeformerFromMirrorableTangents(InDeformer, TangentInfo, KeyPositions);
	return FLatticeTangentsPivotOp(
		InCurveId, MoveTemp(PivotDeformer), MoveTemp(TangentInfo.MirrorableKeys), MoveTemp(TangentInfo.InitialAttributes)
		);
}

void FLatticeTangentsPivotOp::OnMoveControlPoints(
	TConstArrayView<int32> InControlPointIndices, TConstArrayView<FVector2D> InNewControlPoints, const FCurveEditor& InCurveEditor
	)
{
	using namespace TangentsPivotDetail;
	if (!ensure(InControlPointIndices.Num() == InNewControlPoints.Num()) || InControlPointIndices.IsEmpty())
	{
		return;
	}

	FCurveModel* CurveModel = InCurveEditor.FindCurve(CurveId);
	if (!CurveModel)
	{
		return;
	}

	// Deform the keys and their pivots by the same control-point move that is applied to the keys.
	const int32 NumKeys = KeyHandles.Num();
	TArray<FVector2D> KeyPositions, ArrivePivots, LeavePivots, SharedPivots;
	KeyPositions.SetNumUninitialized(NumKeys);
	ArrivePivots.SetNumUninitialized(NumKeys);
	LeavePivots.SetNumUninitialized(NumKeys);
	SharedPivots.SetNumUninitialized(NumKeys);

	// This runs in parallel, which is why the above arrays were be preallocated.
	PivotDeformer.UpdateControlPoints(InControlPointIndices, InNewControlPoints,
		[&KeyPositions, &ArrivePivots, &LeavePivots, &SharedPivots](const FPivotPoint& Meta, const FVector2D& NewPosition)
		{
			switch (Meta.Role)
			{
			case EPointRole::Key: KeyPositions[Meta.KeyIndex] = NewPosition; break;
			case EPointRole::ArrivePivot: ArrivePivots[Meta.KeyIndex] = NewPosition; break;
			case EPointRole::LeavePivot: LeavePivots[Meta.KeyIndex] = NewPosition; break;
			case EPointRole::SharedPivot: SharedPivots[Meta.KeyIndex] = NewPosition; break;
			default: checkNoEntry();
			}
		});

	// Mirror the pivot placement in Make: RCTM_Break recomputes each tangent from its own pivot; RCTM_User derives both from
	// the single shared pivot so they remain colinear.
	for (int32 Index = 0; Index < NumKeys; ++Index)
	{
		FKeyAttributes& Attributes = AttributesToSet[Index];
		const bool bIsBreak = Attributes.HasTangentMode() && Attributes.GetTangentMode() == RCTM_Break;
		if (bIsBreak)
		{
			if (Attributes.HasArriveTangent())
			{
				Attributes.SetArriveTangent(ComputeSlope(KeyPositions[Index], ArrivePivots[Index]));
			}
			if (Attributes.HasLeaveTangent())
			{
				Attributes.SetLeaveTangent(ComputeSlope(KeyPositions[Index], LeavePivots[Index]));
			}
		}
		else if (Attributes.HasArriveTangent() || Attributes.HasLeaveTangent())
		{
			const double Slope = ComputeSlope(KeyPositions[Index], SharedPivots[Index]);
			if (Attributes.HasArriveTangent())
			{
				Attributes.SetArriveTangent(Slope);
			}
			if (Attributes.HasLeaveTangent())
			{
				Attributes.SetLeaveTangent(Slope);
			}
		}
	}

	CurveModel->SetKeyAttributes(KeyHandles, AttributesToSet);
}
}
