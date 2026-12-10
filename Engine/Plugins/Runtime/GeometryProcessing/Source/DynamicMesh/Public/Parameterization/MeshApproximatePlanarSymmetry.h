// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "FrameTypes.h"

#define UE_API DYNAMICMESH_API

namespace UE
{
namespace Geometry
{

/**
 * Detects an approximate plane of reflective symmetry for a triangle mesh.
 *
 * Samples high-curvature significant points, generates candidate planes as their perpendicular
 * bisectors, and picks the plane that mirrors the most significant points back onto the mesh.
 * Additionally can refine a symmetry plane estimate by a ICP optimization.
 */
class FMeshApproximatePlanarSymmetry
{
public:
	/** Number of high-curvature significant points to extract; capped internally. Higher = slower but more reliable. */
	int32 NumSignificantPoints = 500;

	/** Min Gaussian-curvature similarity for two points to form a candidate mirror pair, as the ratio (smaller |curvature| / larger |curvature|). Pairs with mismatched curvature sign or ~zero curvature are rejected. */
	double CurvatureRatioMin = 0.5;

	/** Maximum angle, in degrees, between two normals to consider them aligned across the mirror. */
	double NormalAlignmentToleranceDeg = 10.0;

	/** Threshold distance to count points as matching across mirror plane, as a fraction of bbox diagonal. If <= 0, set automatically from the mesh average edge length (with a small floor). */
	double MirrorMatchDistanceRel = 0.0;

	/** Max number of candidate planes to average into the final result (if doing so improves matches, and the plane is ~aligned). Only used by Find(). */
	int32 MaxTopPlanesToAverage = 16;

	/** If > 0, Find() / FindConstrained() / FindCardinal() fail when Confidence (fraction of significant points with a mirror match; see FResult::Confidence) is below this. Evaluated on the plane as found, before optional refinement. */
	double MinConfidence = 0.0;

	/** Hard cap on iterations for RefinePlane(). Clamped to >= 1. */
	int32 MaxRefinementIterations = 10;

	/** Convergence tolerance on the per-iteration tangent rotation of the plane normal, in radians (~0.006 degrees by default). */
	double RefinementAngleTolerance = 1e-4;

	/** Convergence tolerance on the per-iteration plane-offset shift, as a fraction of bbox diagonal. */
	double RefinementOriginTolerance = 1e-4;

	/** Minimum number of mirror correspondences for RefinePlane() to attempt a refinement step; below this the input plane is returned unmodified. */
	int32 MinRefinementCorrespondences = 5;

	/** Multiplier on Trace(J^T J) added to the diagonal of the per-iteration LS system in RefinePlane (Tikhonov regularization). Damps rank-deficient null directions so the plane converges to the closest valid mirror rather than free-sliding along a symmetry family. 0 disables. */
	double RefinementDampingWeight = 1e-3;

	struct FResult
	{
		/** Discovered symmetry plane. Z axis is the plane normal; origin lies on the plane. */
		FFrame3d Plane;

		/** Number of significant points whose mirror landed on the mesh (within match tolerance of a vertex with an aligned normal). */
		int32 VoteCount = 0;

		/** Number of significant points actually used (may be less than NumSignificantPoints on small / smooth meshes). */
		int32 NumSignificantPointsUsed = 0;

		/** Number of candidate planes scored. Capped at the reservoir size for Find(); equals NumCandidatePairsConsidered for FindConstrained(). */
		int32 NumCandidatePairs = 0;

		/** Find() only: total candidate pairs that passed all filters before reservoir-sampling. Much larger than NumCandidatePairs means filters didn't cull and Find ran on a random subset. */
		int32 NumCandidatePairsConsidered = 0;

		/** Number of top-scoring planes merged by the greedy averaging loop. 1 means no averaging. */
		int32 NumPlanesAveraged = 0;

		/** VoteCount / NumSignificantPointsUsed, in [0, 1]. */
		double Confidence = 0.0;
	};

	/**
	 * Search for the best approximate symmetry plane via the unconstrained candidate-pair pipeline.
	 *
	 * @param RefineTree If non-null and a plane is found, RefinePlane will be called w/ this tree. Must be built over the input Mesh. If refined plane doesn't improve result, will be silently ignored.
	 * @return true if a plane was found and MinConfidence was met.
	 */
	UE_API bool Find(
		const FDynamicMesh3& Mesh,
		FResult& ResultOut,
		const FDynamicMeshAABBTree3* RefineTree = nullptr) const;

	/**
	 * Search for the best symmetry plane whose normal is one of ConstraintNormals. For each provided
	 * normal the offset is exhaustively searched; the (normal, offset) with the most mirror-matched
	 * points wins.
	 *
	 * @param RefineTree If non-null and a plane is found, RefinePlane will be called w/ this tree. Must be built over the input Mesh. If refined plane doesn't improve result, will be silently ignored.
	 * @return true if a plane was found and MinConfidence was met.
	 */
	UE_API bool FindConstrained(
		const FDynamicMesh3& Mesh,
		TArrayView<const FVector3d> ConstraintNormals,
		FResult& ResultOut,
		const FDynamicMeshAABBTree3* RefineTree = nullptr) const;

	/** Convenience: FindConstrained with the three cardinal axes. */
	bool FindCardinal(
		const FDynamicMesh3& Mesh,
		FResult& ResultOut,
		const FDynamicMeshAABBTree3* RefineTree = nullptr) const
	{
		const FVector3d Axes[3] = { FVector3d::UnitX(), FVector3d::UnitY(), FVector3d::UnitZ() };
		return FindConstrained(Mesh, TArrayView<const FVector3d>(Axes, 3), ResultOut, RefineTree);
	}

	/**
	 * Locally refine an approximate mirror-symmetry plane via symmetric-objective ICP (Rusinkiewicz
	 * 2019). Each iteration mirrors the significant points across the current plane, finds the
	 * closest point on the mesh surface for each via the AABB tree, and solves a linear least-squares
	 * system for the plane perturbation. Reverts to the input if result would increase error, so
	 * the worst case is a no-op.
	 *
	 * MirrorMatchDistanceRel bounds the closest-point search radius -- mirrored points beyond it are
	 * treated as unmatched.
	 *
	 * @param InOutPlane Frame with Z-axis and position defining the plane to refine. Ideally a close starting guess.
	 * @param bLockNormal If true, restrict refinement to moving centroid along fixed normal. Otherwise, refine normal as well.
	 * @return true if the plane was updated in place; false on invalid input, too few correspondences,
	 *         or safeguard revert.
	 */
	UE_API bool RefinePlane(
		const FDynamicMeshAABBTree3& Tree,
		FFrame3d& InOutPlane,
		bool bLockNormal = false) const;
};

} // end namespace UE::Geometry
} // end namespace UE

#undef UE_API
