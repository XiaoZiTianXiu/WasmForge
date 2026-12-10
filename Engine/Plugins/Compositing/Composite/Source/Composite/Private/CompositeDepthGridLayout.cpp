// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositeDepthGridLayout.h"

#if WITH_EDITOR

#include "DynamicMesh/DynamicMesh3.h"
#include "Generators/RectangleMeshGenerator.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"
#include "Misc/AssertionMacros.h"

namespace UE::Composite::DepthGrid
{
	bool BuildGridMesh(const FIntVector2& NumCells, UE::Geometry::FDynamicMesh3& OutMesh)
	{
		// The property clamps only cover the details panel, so a programmatic caller arrives unbounded. What is
		// reapplied here is the lower bound, below, and the aggregate vertex budget: the per-axis ClampMax is
		// deliberately not, since MaxNumVertices is what actually bounds a buildable grid.
		if (!IsWithinVertexBudget(NumCells))
		{
			return false;
		}

		const FIntVector2 ClampedNumCells = GetClampedCellCounts(NumCells);
		const int32 NumVerticesX = GetVertexCount(ClampedNumCells.X);
		const int32 NumVerticesY = GetVertexCount(ClampedNumCells.Y);

		UE::Geometry::FRectangleMeshGenerator RectangleGenerator;
		RectangleGenerator.Width = 1;
		RectangleGenerator.Height = 1;
		RectangleGenerator.WidthVertexCount = NumVerticesX;
		RectangleGenerator.HeightVertexCount = NumVerticesY;
		RectangleGenerator.bSinglePolyGroup = true;
		RectangleGenerator.Generate();

		// FRectangleMeshGenerator emits vertices row-major with UVs parented one to one, so positions and UVs
		// can be rewritten in place, reusing its triangulation and winding unchanged.
		check(RectangleGenerator.Vertices.Num() == NumVerticesX * NumVerticesY);
		check(RectangleGenerator.UVs.Num() == RectangleGenerator.Vertices.Num());

		for (int32 IndexY = 0; IndexY < NumVerticesY; ++IndexY)
		{
			const double ParameterY = GetVertexParameter(IndexY, ClampedNumCells.Y);

			for (int32 IndexX = 0; IndexX < NumVerticesX; ++IndexX)
			{
				const double ParameterX = GetVertexParameter(IndexX, ClampedNumCells.X);
				const int32 VertexIndex = IndexY * NumVerticesX + IndexX;

				// This 0.5 is not the half-cell offset, which GetVertexParameter already applied: a Width/Height
				// of 1 centers the rectangle on the origin, so [0,1] maps to [-0.5, 0.5].
				RectangleGenerator.Vertices[VertexIndex] = FVector3d(ParameterX - 0.5, ParameterY - 0.5, 0.0);
				RectangleGenerator.UVs[VertexIndex] = FVector2f(static_cast<float>(ParameterX), static_cast<float>(ParameterY));
			}
		}

		OutMesh = UE::Geometry::FDynamicMesh3(&RectangleGenerator);

		return true;
	}
}

#endif // WITH_EDITOR
