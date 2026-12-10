// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR

#include "CoreTypes.h"
#include "Math/IntVector.h"
#include "Math/UnrealMathUtility.h"

namespace UE::Geometry { class FDynamicMesh3; }

/**
 * The depth material derives its sampling UV by projecting vertex world position through
 * CameraViewProjectionMatrix, so vertex position, not UV0, decides which texel a vertex reads. A uniform
 * lattice lands on texel boundaries; cell centers leave half a texel either side. Shifting the sample in
 * the material instead would move depth off the colour, which is sampled at the unshifted UV.
 *
 * Nearest sampling makes this correctness rather than sharpness: floor(UV * TextureSize) on a boundary
 * resolves by whichever way the interpolated UV rounds, so the texel read is arbitrary. Alignment holds
 * only where the subsample factor k, the depth texture resolution divided by the grid resolution, is odd:
 * interior vertex i lands on texel k * (i - 0.5), a texel center at odd k and a boundary at even k. Note
 * that this is a condition on k, not on the grid resolution itself. The default resolution is half the
 * plate, k = 2, so nearest sampling requires raising UCompositeDepthMeshComponent::GridResolution rather
 * than relying on the shipped default.
 */
namespace UE::Composite::DepthGrid
{
	/**
	 * Cell counts below one are clamped up, everywhere in this namespace: the vertex mapping divides by the cell
	 * count, and one cell is the smallest thing a grid can be.
	 */
	inline int32 GetClampedCellCount(int32 NumCells)
	{
		return FMath::Max(NumCells, 1);
	}

	/** Cell counts of a whole grid, each clamped as GetClampedCellCount() clamps it. */
	inline FIntVector2 GetClampedCellCounts(const FIntVector2& NumCells)
	{
		return FIntVector2(GetClampedCellCount(NumCells.X), GetClampedCellCount(NumCells.Y));
	}

	/** Vertex count along an axis: one per cell center, plus the two margin ring vertices. */
	inline int32 GetVertexCount(int32 NumCells)
	{
		return GetClampedCellCount(NumCells) + 2;
	}

	/**
	 * Vertex budget for a whole grid. The per-axis property clamp cannot bound this on its own: it applies to
	 * both axes, so it either refuses a 4K plate or admits a square grid twice its size. Fits any 16:9 plate up
	 * to 4K.
	 */
	inline constexpr int64 MaxNumVertices = 10 * 1024 * 1024;

	/** Vertices a whole grid needs. */
	inline int64 GetTotalVertexCount(const FIntVector2& NumCells)
	{
		// Widened before the margin ring is added, rather than routing through GetVertexCount(), so a cell count near
		// INT32_MAX cannot overflow into a count small enough for IsWithinVertexBudget() to admit.
		const int64 NumVerticesX = int64(GetClampedCellCount(NumCells.X)) + 2;
		const int64 NumVerticesY = int64(GetClampedCellCount(NumCells.Y)) + 2;

		return NumVerticesX * NumVerticesY;
	}

	/** Can a grid this size be generated? */
	inline bool IsWithinVertexBudget(const FIntVector2& NumCells)
	{
		return GetTotalVertexCount(NumCells) <= MaxNumVertices;
	}

	/**
	 * Normalized [0,1] position of grid vertex Index along an axis subdivided into NumCells cells.
	 *
	 * Interior vertices land on cell centers, so index 1 is the first and index NumCells the last. Indices 0
	 * and NumCells + 1 would fall half a cell outside [0,1] and are clamped to the edges instead, forming a
	 * half-width border ring that keeps the frustum covered.
	 *
	 * @param Index    Vertex index along the axis, in [0, GetVertexCount(NumCells) - 1].
	 * @param NumCells Cells along the axis, clamped up by GetClampedCellCount().
	 */
	inline double GetVertexParameter(int32 Index, int32 NumCells)
	{
		return FMath::Clamp((Index - 0.5) / GetClampedCellCount(NumCells), 0.0, 1.0);
	}

	/**
	 * Build the depth grid as a unit rectangle on the XY plane, centered on the origin.
	 *
	 * UV0 is set to the normalized vertex position, matching the screen UV the depth material derives by
	 * projection. Cell counts below one are clamped up.
	 *
	 * @return False, leaving OutMesh untouched, when the grid is over MaxNumVertices. Refused rather than
	 *         shrunk, so a saved asset's name cannot claim a resolution it was not built for.
	 */
	bool BuildGridMesh(const FIntVector2& NumCells, UE::Geometry::FDynamicMesh3& OutMesh);
}

#endif // WITH_EDITOR
