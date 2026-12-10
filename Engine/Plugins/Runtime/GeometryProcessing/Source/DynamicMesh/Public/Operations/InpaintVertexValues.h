// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Templates/PimplPtr.h"

#define UE_API DYNAMICMESH_API

class FProgressCancel;

namespace UE
{
namespace Geometry
{

class FDynamicMesh3;

namespace Private
{
	// Cached, Eigen-backed solver state.
	struct FInpaintSolverState;
}

/** Options controlling the InpaintVertexValues solve. */
struct FInpaintVertexValuesOptions
{
	/** If true, use the intrinsic Delaunay mesh to construct the sparse cotangent Laplacian matrix. */
	bool bUseIntrinsicLaplacian = false;

	/** If true, the quadratic solve parallelizes across value channels. */
	bool bUseParallel = true;

	/** Optional handle used to cancel the running solve. */
	FProgressCancel* Progress = nullptr;
};

/**
 * A single sparse per-vertex value: the Value of one Channel at one mesh VertexID.
 * Used both to specify known (fixed) constraints and to return solved values.
 */
struct FInpaintVertexValueEntry
{
	int32 VertexID = 0;
	int32 Channel = 0;
	double Value = 0.0;
};

/**
 * Smoothly inpaint per-vertex multi-channel values across a mesh.
 *
 * Given known ("fixed") values at a subset of vertices, the remaining (variable) vertices receive values
 * that minimize the biharmonic-style energy trace(W^t Q W) with Q = -L + L*M^-1*L (L is the cotangent
 * Laplacian, M the Voronoi mass matrix), subject to the fixed values being held constant.
 *
 * The solver is attribute-type agnostic: it has no knowledge of what the channels represent (bone weights,
 * color components, morph deltas, ...). In particular it performs NO normalization of the result; callers
 * are responsible for any per-vertex normalization, pruning, or clamping appropriate to their attribute.
 *
 * Values are passed and returned in a sparse (VertexID, Channel, Value) form so that attributes with many
 * mostly-zero channels (e.g. skin weights over a large skeleton) do not require a dense matrix.
 *
 * @param InMesh			Target mesh whose connectivity defines the Laplacian.
 * @param InNumChannels		Number of value channels per vertex (the column count of the solve).
 * @param InFixedVertices	Distinct mesh vertex IDs whose values are known and held fixed.
 * @param InFixedValues		Known values. every entry's VertexID must be present in FixedVertices and every
 * 							Channel must be in [0, NumChannels). Channels with no entry are treated as 0.
 * @param InOptions			Solve options.
 * @param OutValues			Solved values for the variable (non-fixed) vertices only. Only non-zero channels
 * 							are emitted. Reset on entry and left empty on failure.
 *
 * @return true on success or false if the inputs were invalid, the solve failed, or it was cancelled.
 * 
 * NOTE: GENERIC INPAINT TRANSFER IS INTERNAL WHILE UNDER ACTIVE DEVELOPMENT.
 */
	
UE_API UE_INTERNAL bool InpaintVertexValues(
	const FDynamicMesh3& InMesh,
	const int32 InNumChannels,
	TConstArrayView<int32> InFixedVertices,
	TConstArrayView<FInpaintVertexValueEntry> InFixedValues,
	const FInpaintVertexValuesOptions& InOptions,
	TArray<FInpaintVertexValueEntry>& OutValues);

/**
 * Stateful inpaint solver that splits InpaintVertexValues into a Precompute step and a Solve step.
 *
 * The biharmonic energy matrix and its quadratic-programming factorization depend only on the mesh connectivity and the fixed-vertex set,
 * not on the channel count or the fixed values.
 * Callers that inpaint several attributes over the same mesh and the same fixed vertices can therefore Precompute once and Solve repeatedly,
 * avoiding the redundant Laplacian assembly and Cholesky factorization that the free InpaintVertexValues function repeats on every call.
 *
 * NOTE: GENERIC INPAINT TRANSFER IS INTERNAL WHILE UNDER ACTIVE DEVELOPMENT.
 */
class UE_INTERNAL FInpaintSolver
{
public:
	UE_API FInpaintSolver();
	UE_API ~FInpaintSolver();

	/**
	 * Build the vertex linearization, the cotangent and mass-weighted Laplacians, the energy matrix,
	 * and pre-factorize the quadratic-programming solve for the given fixed-vertex set.
	 * The result can be reused across any number of Solve() calls that share this mesh and fixed-vertex set.
	 *
	 * @param InMesh			Target mesh whose connectivity defines the Laplacian.
	 * @param InFixedVertices	Distinct mesh vertex IDs whose values are held fixed during the solve.
	 * @param InOptions			Solve options.
	 * @return true on success, false if the inputs were invalid, the factorization failed, or it was cancelled.
	 */
	UE_API bool Precompute(
		const FDynamicMesh3& InMesh,
		TConstArrayView<int32> InFixedVertices,
		const FInpaintVertexValuesOptions& InOptions);

	/** @return true once Precompute() has succeeded and the solver is ready to Solve(). */
	UE_API bool IsValid() const;

	/**
	 * Solve for the variable (non-fixed) vertices using the precomputed energy matrix and factorization.
	 *
	 * @param InNumChannels		Number of value channels per vertex (the column count of the solve).
	 * @param InFixedValues		Known values. Every entry's VertexID must be present in the fixed-vertex set
	 * 							passed to Precompute() and every Channel must be in [0, NumChannels).
	 * @param OutValues			Solved values for the variable vertices only. Only non-zero channels are
	 * 							emitted. Reset on entry and left empty on failure.
	 * @return true on success, false if the inputs were invalid, the solve failed, or it was cancelled.
	 */
	UE_API bool Solve(
		const int32 InNumChannels,
		TConstArrayView<FInpaintVertexValueEntry> InFixedValues,
		TArray<FInpaintVertexValueEntry>& OutValues) const;

private:
	TPimplPtr<Private::FInpaintSolverState> State;
};

} // namespace Geometry
} // namespace UE

#undef UE_API
