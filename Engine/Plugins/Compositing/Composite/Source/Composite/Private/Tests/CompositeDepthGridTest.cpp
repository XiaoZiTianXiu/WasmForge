// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CompositeDepthGridLayout.h"

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"
#include "Misc/AutomationTest.h"

namespace UE::Composite::Tests
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeDepthGridLayoutTest,
		"Composite.UnitTests.DepthGridLayout",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FCompositeDepthGridLayoutTest::RunTest(const FString& Parameter)
	{
		using namespace UE::Composite::DepthGrid;

		// A regression here shifts the reconstructed surface half a cell against the plate rather than
		// failing outright, so the whole parameter table is pinned.
		{
			constexpr int32 NumCells = 4;
			const TArray<double> ExpectedParameters = { 0.0, 0.125, 0.375, 0.625, 0.875, 1.0 };

			TestEqual(TEXT("Vertex count for four cells"), GetVertexCount(NumCells), ExpectedParameters.Num());

			for (int32 Index = 0; Index < ExpectedParameters.Num(); ++Index)
			{
				TestEqual(FString::Printf(TEXT("Vertex parameter %d of four cells"), Index),
					GetVertexParameter(Index, NumCells), ExpectedParameters[Index]);
			}

			const double MarginSpacing = ExpectedParameters[1] - ExpectedParameters[0];
			const double InteriorSpacing = ExpectedParameters[2] - ExpectedParameters[1];
			TestEqual(TEXT("Margin ring is half an interior cell wide"), 2.0 * MarginSpacing, InteriorSpacing);
		}

		// A single cell is the smallest layout the clamped GridResolution admits.
		{
			TestEqual(TEXT("Vertex count for one cell"), GetVertexCount(1), 3);
			TestEqual(TEXT("Single cell leading edge"), GetVertexParameter(0, 1), 0.0);
			TestEqual(TEXT("Single cell center"), GetVertexParameter(1, 1), 0.5);
			TestEqual(TEXT("Single cell trailing edge"), GetVertexParameter(2, 1), 1.0);
		}

		{
			constexpr int32 NumCellsX = 4;
			constexpr int32 NumCellsY = 3;
			const int32 NumVerticesX = GetVertexCount(NumCellsX);
			const int32 NumVerticesY = GetVertexCount(NumCellsY);

			UE::Geometry::FDynamicMesh3 GridMesh;

			// Everything below indexes the mesh by computed vertex index, so a failed build has to stop here rather
			// than walk an unpopulated mesh.
			if (!TestTrue(TEXT("Grid built"), BuildGridMesh(FIntVector2(NumCellsX, NumCellsY), GridMesh)))
			{
				return false;
			}

			TestEqual(TEXT("Grid vertex count"), GridMesh.VertexCount(), NumVerticesX * NumVerticesY);
			TestEqual(TEXT("Grid triangle count"), GridMesh.TriangleCount(), 2 * (NumVerticesX - 1) * (NumVerticesY - 1));

			if (!TestNotNull(TEXT("Grid has attributes"), GridMesh.Attributes()))
			{
				return false;
			}

			// FDynamicMesh3::Copy appends UV elements in generator order, so element index == vertex index.
			const UE::Geometry::FDynamicMeshUVOverlay* UVOverlay = GridMesh.Attributes()->PrimaryUV();
			if (!TestNotNull(TEXT("Grid has a primary UV overlay"), UVOverlay))
			{
				return false;
			}

			// The loop reads one element per vertex, so a short overlay would be indexed past its end.
			if (!TestEqual(TEXT("Grid UV element count"), UVOverlay->ElementCount(), GridMesh.VertexCount()))
			{
				return false;
			}

			for (int32 IndexY = 0; IndexY < NumVerticesY; ++IndexY)
			{
				for (int32 IndexX = 0; IndexX < NumVerticesX; ++IndexX)
				{
					const int32 VertexIndex = IndexY * NumVerticesX + IndexX;
					const FVector3d Position = GridMesh.GetVertex(VertexIndex);
					const FVector2f UV = UVOverlay->GetElement(VertexIndex);

					const double ExpectedX = GetVertexParameter(IndexX, NumCellsX);
					const double ExpectedY = GetVertexParameter(IndexY, NumCellsY);

					TestEqual(FString::Printf(TEXT("Vertex %d position X"), VertexIndex), Position.X, ExpectedX - 0.5);
					TestEqual(FString::Printf(TEXT("Vertex %d position Y"), VertexIndex), Position.Y, ExpectedY - 0.5);
					TestEqual(FString::Printf(TEXT("Vertex %d position Z"), VertexIndex), Position.Z, 0.0);

					TestEqual(FString::Printf(TEXT("Vertex %d UV U"), VertexIndex), static_cast<double>(UV.X), ExpectedX);
					TestEqual(FString::Printf(TEXT("Vertex %d UV V"), VertexIndex), static_cast<double>(UV.Y), ExpectedY);
				}
			}
		}

		// Cell counts below one would divide by zero in the parameter mapping, so every helper clamps them up. They
		// have to agree on that clamp: a GetVertexCount() that did not clamp would report a grid two vertices per
		// axis while BuildGridMesh() produced three.
		{
			TestEqual(TEXT("Non-positive cell counts clamp in the axis vertex count"), GetVertexCount(0), GetVertexCount(1));
			TestEqual(TEXT("Non-positive cell counts clamp in the total vertex count"), GetTotalVertexCount(FIntVector2(0, -4)), int64(9));
			TestEqual(TEXT("Non-positive cell counts clamp in the parameter mapping"), GetVertexParameter(1, 0), GetVertexParameter(1, 1));

			UE::Geometry::FDynamicMesh3 ClampedMesh;
			TestTrue(TEXT("Non-positive cell counts are accepted"), BuildGridMesh(FIntVector2(0, -4), ClampedMesh));

			TestEqual(TEXT("Non-positive cell counts clamp to a single cell"), ClampedMesh.VertexCount(), 9);
		}

		// The budget has to admit any real plate while refusing a square grid at the same per-axis clamp.
		{
			TestTrue(TEXT("Default resolution is within budget"), IsWithinVertexBudget(FIntVector2(1920 / 2, 1080 / 2)));
			TestTrue(TEXT("A 4K plate is within budget"), IsWithinVertexBudget(FIntVector2(4096, 2160)));
			TestFalse(TEXT("A square grid at the per-axis clamp is over budget"), IsWithinVertexBudget(FIntVector2(4096, 4096)));

			UE::Geometry::FDynamicMesh3 RefusedMesh;
			TestFalse(TEXT("An over-budget grid is refused"), BuildGridMesh(FIntVector2(4096, 4096), RefusedMesh));
			TestEqual(TEXT("A refused grid leaves the mesh empty"), RefusedMesh.VertexCount(), 0);
		}

		return true;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
