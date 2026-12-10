// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ContainersFwd.h"
#include "CurveDataAbstraction.h"
#include "CurveEditorTypes.h"
#include "Curves/KeyHandle.h"
#include "HAL/Platform.h"
#include "Math/Vector2D.h"
#include "Tools/Lattice/LatticeDeformer2D.h"
#include "Tools/Lattice/LatticeFwd.h"

class FCurveEditor;
template<typename OptionalType> struct TOptional;

namespace UE::CurveEditorTools
{
/** Distinguishes the points tracked by PivotDeformer. */
enum class EPointRole : uint8
{
	Key,
	/** RCTM_Break keys use an independent pivot per tangent. */
	ArrivePivot,
	LeavePivot,
	/** RCTM_User keys use a single pivot that drives both tangents, keeping them colinear through the key. */
	SharedPivot,
};

/** Meta-data attached to each point added to PivotDeformer. */
struct FPivotPoint
{
	/** Index into KeyHandles / AttributesToSet of the key this point belongs to. */
	int32 KeyIndex = INDEX_NONE;
	/** Whether this point is the key itself or one of its tangent pivots. */
	EPointRole Role = EPointRole::Key;
};

/**
 * Adjusts user-specified tangents while a lattice deforms its keys, be that by dragging a control point, an edge, or by
 * flattening an edge onto its opposite.
 *
 * Rather than interpolating the tangent value toward zero (which only produces the intended visual result for the top/bottom
 * edge), this op places an invisible pivot point at the tip of each tangent handle and deforms it with the same lattice
 * operation that moves the keys. The new tangent is read back as the slope between the deformed key and its deformed pivot.
 * Because the pivots live in absolute key space - the same space the tangent slope is defined in - the result honours the
 * curve editor's per-axis view scaling without any explicit angle conversion.
 *
 * The resulting behaviour:
 * - Dragging top/bottom edge: flattens and then flips past the opposite edge (as with the previous interpolation).
 * - Dragging left/right edge: the handle rotates toward the Y-axis (steeper) and flips, which is what users expect. There is
 *   no need for a "maximum tangent" to interpolate to, since the slope naturally diverges as the edges meet.
 * - Dragging a control point: the bilinear deformation naturally falls off with distance from the moved corner.
 *
 * @note This operation only affects tangents. Key positions must be adjusted separately using the lattice grid algorithm.
 */
class FLatticeTangentsPivotOp
{
public:

	/**
	 * Creates an op for a curve.
	 * @return Set only if the curve has user-specified tangents (RCTM_User / RCTM_Break) that need adjusting.
	 */
	static TOptional<FLatticeTangentsPivotOp> Make(
		const FCurveModelID& InCurveId, const FPerCurveDeformer2D& InDeformer, const FCurveEditor& InCurveEditor UE_LIFETIMEBOUND
		);

	/**
	 * Applies a control-point move to the pivots and recomputes the affected tangents.
	 * @param InControlPointIndices The control points that moved (same indexing as the per-curve deformer).
	 * @param InNewControlPoints Their new positions, in absolute key space. Same length as InControlPointIndices.
	 */
	void OnMoveControlPoints(
		TConstArrayView<int32> InControlPointIndices, TConstArrayView<FVector2D> InNewControlPoints, const FCurveEditor& InCurveEditor
		);

private:

	/** The curve whose tangents are adjusted. */
	const FCurveModelID CurveId;

	/** Holds each key and its tangent pivots. Deformed by the same control-point moves that are applied to the keys. */
	TLatticeDeformer2D<FPivotPoint> PivotDeformer;

	/** The keys whose tangents are adjusted. */
	const TArray<FKeyHandle> KeyHandles;
	/** Same length as KeyHandles. Initialized from the keys' attributes; only the tangent slopes are overwritten. */
	TArray<FKeyAttributes> AttributesToSet;

	explicit FLatticeTangentsPivotOp(
		const FCurveModelID& InCurveId, TLatticeDeformer2D<FPivotPoint>&& InPivotDeformer,
		TArray<FKeyHandle>&& InKeyHandles, TArray<FKeyAttributes>&& InAttributesToSet
		);
};
}
