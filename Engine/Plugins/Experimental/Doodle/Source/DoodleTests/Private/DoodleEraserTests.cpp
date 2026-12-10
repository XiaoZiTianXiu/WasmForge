// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/AllOf.h"
#include "Algo/Compare.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Set.h"
#include "DoodleScene.h"
#include "DoodleSceneFunctions.h"
#include "Geometry/DoodleGeo.h"
#include "Geometry/DoodleGeoScene.h"
#include "Math/Box2D.h"
#include "Math/Color.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Primitives/DoodleEraser.h"
#include "Primitives/DoodleFreeLine.h"

namespace UE::Doodle
{
namespace Tests
{
namespace Private
{
namespace
{

/** Adds a straight free line between the given points, returning its id */
FGuid AddFreeLine(FDoodleScene& InOutScene, FVector2f InStart, FVector2f InEnd, float InSize, uint32 InDrawOrder)
{
	const int32 Index = InOutScene.FreeLines.AddFreeLine(
		{
			.Stroke = { .Points = { InStart, InEnd } },
			.BrushStyle = { .Size = InSize, .Color = FLinearColor::White },
			.Desc = { .DrawOrder = InDrawOrder },
		});
	return InOutScene.FreeLines.GetPrimitiveIds()[Index];
}

/** Erases the area along the given points from each of the given primitives, with an eraser of its own */
bool Erase(FDoodleScene& InOutScene, TConstArrayView<FVector2f> InPoints, const FEraserStyle& InStyle, const TArray<FGuid>& InPrimitiveIds)
{
	TArray<FErasePath> Paths;
	for (const FGuid& PrimitiveId : InPrimitiveIds)
	{
		Paths.Add(FErasePath
			{
				.PrimitiveId = PrimitiveId,
				.Points = TArray<FVector2f>(InPoints),
			});
	}
	return ErasePrimitives(InOutScene, FGuid::NewGuid(), Paths, InStyle);
}

/** Erases the area along the given points from each of the given primitives, with a new hard eraser */
bool Erase(FDoodleScene& InOutScene, TConstArrayView<FVector2f> InPoints, float InSize, const TArray<FGuid>& InPrimitiveIds)
{
	return Erase(InOutScene, InPoints, FEraserStyle{ .Size = InSize }, InPrimitiveIds);
}

/** Builds the geometry, erase data and placement of a scene */
struct FBuiltScene
{
	void Build(const FDoodleScene& InScene)
	{
		GatherGeometryScenePrimitives(Primitives, InScene);
		BuildGeometryScene(GeometryScene, GeometryCache, Primitives, InScene, FGeometryOptions());
		BuildGeometrySceneErase(GeometryErase, GeometryCache, Primitives, InScene);
		PlaceGeometryScenePrimitives(Placement, GeometryScene, Primitives, InScene);
	}

	/** Builds only the erase data again */
	void BuildErase(const FDoodleScene& InScene)
	{
		BuildGeometrySceneErase(GeometryErase, GeometryCache, Primitives, InScene);
	}

	/** Index of the primitive with the given id */
	int32 IndexOf(const FGuid& InId) const
	{
		return Primitives.Ids.IndexOfByKey(InId);
	}

	/** Whether the primitive with the given id is erased fully at the given point of its own space */
	bool IsErasedAt(const FGuid& InId, FVector2f InPoint) const
	{
		return IsErased(GeometryErase, IndexOf(InId), InPoint);
	}

	/** How much of the primitive with the given id is left at the given point of its own space */
	float GetVisibilityAt(const FGuid& InId, FVector2f InPoint) const
	{
		return GetEraseVisibility(GeometryErase, IndexOf(InId), InPoint);
	}

	/** Ids of the primitives overlapping a small box around the given point */
	TSet<FGuid> GetPrimitivesAt(FVector2f InPoint) const
	{
		return GetPrimitivesIn(FBox2f::BuildAABB(InPoint, FVector2f(1.f)));
	}

	/** Ids of the primitives whose shown geometry overlaps the given box */
	TSet<FGuid> GetPrimitivesIn(const FBox2f& InBox) const
	{
		TSet<FGuid> Ids;
		ForEachOverlappingPrimitive(GeometryScene, GeometryErase, Placement, Primitives, InBox,
			[&Ids](const FGuid& InId)
			{
				Ids.Add(InId);
				return true;
			});
		return Ids;
	}

	FGeometryPrimitives Primitives;
	FGeometryCache GeometryCache;
	FGeometryScene GeometryScene;
	FGeometrySceneErase GeometryErase;
	FGeometryScenePlacement Placement;
};

} // Anonymous namespace
} // Private

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleErasersSceneDataTest, "VirtualProduction.Doodle.Erasers.SceneData", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleErasersSceneDataTest::RunTest(const FString& InParameters)
{
	FDoodleScene Scene;
	const FGuid LineA = Private::AddFreeLine(Scene, FVector2f(0.f, 10.f), FVector2f(100.f, 10.f), 10.f, 1);
	const FGuid LineB = Private::AddFreeLine(Scene, FVector2f(0.f, 50.f), FVector2f(100.f, 50.f), 10.f, 2);
	Scene.MarkDirty();

	constexpr float EraserSize = 20.f;
	const FVector2f Path[] = { FVector2f(50.f, 0.f), FVector2f(50.f, 30.f) };

	bool bResult = true;
	bResult &= TestFalse(TEXT("Erasing primitives the scene doesn't have changes nothing"), Private::Erase(Scene, Path, EraserSize, { FGuid::NewGuid() }));
	bResult &= TestEqual(TEXT("No eraser without anything to erase"), Scene.Erasers.Num(), 0);

	const FGuid GeometryChangeId = Scene.GetGeometryChangeId();
	const FGuid EraseChangeId = Scene.GetEraseChangeId();
	const FGuid TransformChangeId = Scene.GetTransformChangeId();

	bResult &= TestTrue(TEXT("Erasing the first line changes the scene"), Private::Erase(Scene, Path, EraserSize, { LineA }));
	bResult &= TestTrue(TEXT("Erasing keeps the geometry change id"), Scene.GetGeometryChangeId() == GeometryChangeId);
	bResult &= TestTrue(TEXT("Erasing keeps the transform change id"), Scene.GetTransformChangeId() == TransformChangeId);
	bResult &= TestTrue(TEXT("Erasing changes the erase change id"), Scene.GetEraseChangeId() != EraseChangeId);

	// Many points along a straight path
	TArray<FVector2f> MultiPointPath;
	for (float Y = 40.f; Y <= 60.f; Y += 2.5f)
	{
		MultiPointPath.Add(FVector2f(50.f, Y));
	}

	Private::Erase(Scene, MultiPointPath, EraserSize, { LineB });
	bResult &= TestEqual(TEXT("One entry per erased path"), Scene.Erasers.Num(), 2);
	bResult &= TestTrue(TEXT("The second entry erases the second line"), Scene.Erasers.GetPrimitiveIds()[1] == LineB);
	bResult &= TestEqual(TEXT("A straight path keeps only its ends"), Scene.Erasers.GetPoints(1).Num(), 2);

	// A straight path along the second line whose width swells in the middle
	FErasePath SwellingPath{ .PrimitiveId = LineB };
	for (float X = 10.f; X <= 90.f; X += 10.f)
	{
		SwellingPath.Points.Add(FVector2f(X, 50.f));
		SwellingPath.Scales.Add(X == 50.f ? 1.5f : 1.f);
	}

	ErasePrimitives(Scene, FGuid::NewGuid(), MakeArrayView(&SwellingPath, 1), FEraserStyle{ .Size = EraserSize });
	bResult &= TestTrue(TEXT("Simplifying keeps the point where only the width changes"), Scene.Erasers.GetStrokeScales(2).Contains(1.5f));
	bResult &= TestTrue(TEXT("An eraser without a style erases fully, with a hard edge"), Scene.Erasers.GetStyle(2).Tip.IsHard());

	// One soft stroke over both lines
	Private::Erase(Scene, Path, FEraserStyle{ .Size = EraserSize, .Tip = { .Opacity = 0.5f, .Hardness = 0.25f } }, { LineA, LineB });
	bResult &= TestTrue(TEXT("A stroke over two lines gives both entries its id"), Scene.Erasers.GetIds()[3] == Scene.Erasers.GetIds()[4]);
	bResult &= TestEqual(TEXT("Each entry keeps the stroke's opacity"), Scene.Erasers.GetStyle(4).Tip.Opacity, 0.5f);
	bResult &= TestEqual(TEXT("Each entry keeps the stroke's hardness"), Scene.Erasers.GetStyle(4).Tip.Hardness, 0.25f);

	bResult &= TestFalse(TEXT("An eraser with no opacity changes nothing"), Private::Erase(Scene, Path, FEraserStyle{ .Size = EraserSize, .Tip = { .Opacity = 0.f } }, { LineA }));

	Private::Erase(Scene, Path, FEraserStyle{ .Size = EraserSize, .Tip = { .Opacity = 2.f, .Hardness = -1.f } }, { LineB });
	bResult &= TestTrue(TEXT("Styles are kept between 0 and 1"), Scene.Erasers.GetStyle(5).Tip.Opacity == 1.f && Scene.Erasers.GetStyle(5).Tip.Hardness == 0.f);

	RemovePrimitives(Scene, { LineA });
	bResult &= TestEqual(TEXT("Removing a line removes its entries"), Scene.Erasers.Num(), 4);
	bResult &= TestTrue(TEXT("The entries left erase the second line"), Algo::AllOf(Scene.Erasers.GetPrimitiveIds(),
		[LineB](const FGuid& InId)
		{
			return InId == LineB;
		}));
	bResult &= TestEqual(TEXT("The entries left keep their paths"), Scene.Erasers.GetPoints(0).Num(), 2);
	bResult &= TestEqual(TEXT("The entries left keep their styles"), Scene.Erasers.GetStyle(2).Tip.Opacity, 0.5f);

	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleErasersErasedAreaTest, "VirtualProduction.Doodle.Erasers.ErasedArea", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleErasersErasedAreaTest::RunTest(const FString& InParameters)
{
	FDoodleScene Scene;
	const FGuid Line = Private::AddFreeLine(Scene, FVector2f(0.f, 10.f), FVector2f(100.f, 10.f), 10.f, 1);

	// Along the line, from light to full pressure. The radius grows from 1 to 7.5.
	const FErasePath TaperedPath
		{
			.PrimitiveId = Line,
			.Points = { FVector2f(20.f, 10.f), FVector2f(80.f, 10.f) },
			.Scales = { 0.2f, 1.5f },
		};
	ErasePrimitives(Scene, FGuid::NewGuid(), MakeArrayView(&TaperedPath, 1), FEraserStyle{ .Size = 10.f });

	Private::FBuiltScene Built;
	Built.Build(Scene);

	bool bResult = true;
	bResult &= TestTrue(TEXT("Erased under the path"), Built.IsErasedAt(Line, FVector2f(50.f, 10.f)));
	bResult &= TestFalse(TEXT("Not erased before the start of the path"), Built.IsErasedAt(Line, FVector2f(15.f, 10.f)));
	bResult &= TestFalse(TEXT("Not erased past the end of the path"), Built.IsErasedAt(Line, FVector2f(90.f, 10.f)));
	bResult &= TestFalse(TEXT("A light press erases a thin area"), Built.IsErasedAt(Line, FVector2f(20.f, 13.f)));
	bResult &= TestTrue(TEXT("A full press erases a wide area"), Built.IsErasedAt(Line, FVector2f(80.f, 13.f)));

	// The erase data is in the line's own space, so moving the line keeps it.
	const TSharedPtr<const FGeometryPrimitiveErase> EraseBeforeMove = Built.GeometryErase.Primitives[Built.IndexOf(Line)];

	const FVector2f Offset(0.f, 100.f);
	OffsetPrimitives(Scene, FScenePrimitiveIndices::Find(Scene, { Line }), Offset);
	Built.Build(Scene);

	bResult &= TestTrue(TEXT("Moving the line keeps its erase data"), EraseBeforeMove.IsValid() && Built.GeometryErase.Primitives[Built.IndexOf(Line)] == EraseBeforeMove);
	bResult &= TestTrue(TEXT("The moved line is still erased under the path"), Built.IsErasedAt(Line, FVector2f(50.f, 10.f)));

	Private::Erase(Scene, { FVector2f(95.f, 100.f), FVector2f(95.f, 120.f) }, 10.f, { Line });
	Built.Build(Scene);
	bResult &= TestTrue(TEXT("Erasing the moved line erases where it is now"), Built.IsErasedAt(Line, FVector2f(95.f, 10.f)));

	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleErasersHitTestTest, "VirtualProduction.Doodle.Erasers.HitTest", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleErasersHitTestTest::RunTest(const FString& InParameters)
{
	FDoodleScene Scene;

	// Erased all over, by a path wider than the line
	const FGuid ErasedLine = Private::AddFreeLine(Scene, FVector2f(0.f, 10.f), FVector2f(100.f, 10.f), 10.f, 1);
	Private::Erase(Scene, { FVector2f(-20.f, 10.f), FVector2f(120.f, 10.f) }, 40.f, { ErasedLine });

	// A wide line with a hole in its middle
	const FGuid Line = Private::AddFreeLine(Scene, FVector2f(0.f, 100.f), FVector2f(400.f, 100.f), 40.f, 2);
	Private::Erase(Scene, { FVector2f(200.f, 100.f) }, 20.f, { Line });

	Private::FBuiltScene Built;
	Built.Build(Scene);

	bool bResult = true;
	bResult &= TestFalse(TEXT("Clicking a fully erased line doesn't select it"), Built.GetPrimitivesAt(FVector2f(50.f, 10.f)).Contains(ErasedLine));
	bResult &= TestFalse(TEXT("A box around a line erased all over doesn't select it"), Built.GetPrimitivesIn(FBox2f(FVector2f(-50.f, -40.f), FVector2f(150.f, 60.f))).Contains(ErasedLine));

	bResult &= TestFalse(TEXT("Clicking the hole doesn't select the line"), Built.GetPrimitivesAt(FVector2f(200.f, 100.f)).Contains(Line));
	bResult &= TestTrue(TEXT("Clicking next to the hole does"), Built.GetPrimitivesAt(FVector2f(200.f, 115.f)).Contains(Line));
	bResult &= TestTrue(TEXT("A box over part of the line and the hole selects it"), Built.GetPrimitivesIn(FBox2f(FVector2f(0.f, 95.f), FVector2f(400.f, 105.f))).Contains(Line));
	bResult &= TestTrue(TEXT("A box around all of the line selects it"), Built.GetPrimitivesIn(FBox2f(FVector2f(-50.f, 50.f), FVector2f(450.f, 150.f))).Contains(Line));

	// The erase data is in the line's own space, so the hole moves with the line
	const FVector2f Offset(50.f, 0.f);
	OffsetPrimitives(Scene, FScenePrimitiveIndices::Find(Scene, { Line }), Offset);
	Built.Build(Scene);

	bResult &= TestFalse(TEXT("Clicking the moved hole doesn't select the line"), Built.GetPrimitivesAt(FVector2f(200.f, 100.f) + Offset).Contains(Line));
	bResult &= TestTrue(TEXT("Clicking where the hole was does"), Built.GetPrimitivesAt(FVector2f(200.f, 100.f)).Contains(Line));

	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleErasersCellsTest, "VirtualProduction.Doodle.Erasers.Cells", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleErasersCellsTest::RunTest(const FString& InParameters)
{
	FDoodleScene Scene;

	// A line wide enough for its erase data to have several rows of cells
	const FGuid Line = Private::AddFreeLine(Scene, FVector2f(0.f, 50.f), FVector2f(100.f, 50.f), 100.f, 1);

	// One straight segment across the whole line, so that its box covers every cell
	Private::Erase(Scene, { FVector2f(-100.f, -100.f), FVector2f(300.f, 300.f) }, 10.f, { Line });

	Private::FBuiltScene Built;
	Built.Build(Scene);

	const FGeometryPrimitiveErase* const Erase = Built.GeometryErase.Primitives[Built.IndexOf(Line)].Get();
	if (!TestNotNull(TEXT("The line has erase data"), Erase))
	{
		return false;
	}

	bool bResult = TestTrue(TEXT("The line's erase data has several rows of cells"), Erase->Height > 2);

	int32 ReachedCellCount = 0;
	for (int32 CellIndex = 0; CellIndex < Erase->Width * Erase->Height; ++CellIndex)
	{
		ReachedCellCount += Erase->IsCellErased(CellIndex) || !Erase->GetCellEntries(CellIndex).IsEmpty() ? 1 : 0;
	}
	bResult &= TestTrue(TEXT("Only the cells near the segment list it"), ReachedCellCount < Erase->Width * Erase->Height);

	// Close to the edge of the erased area on both sides, across the borders of the cells the segment crosses
	bool bErasedAlongPath = true;
	for (float X = 10.f; X <= 90.f; X += 1.f)
	{
		bErasedAlongPath &= Built.IsErasedAt(Line, FVector2f(X + 3.4f, X - 3.4f));
		bErasedAlongPath &= Built.IsErasedAt(Line, FVector2f(X - 3.4f, X + 3.4f));
	}
	bResult &= TestTrue(TEXT("Erased all along the path"), bErasedAlongPath);
	bResult &= TestFalse(TEXT("Whole away from the path"), Built.IsErasedAt(Line, FVector2f(20.f, 50.f)));

	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleErasersEraseDataTest, "VirtualProduction.Doodle.Erasers.EraseData", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleErasersEraseDataTest::RunTest(const FString& InParameters)
{
	FDoodleScene Scene;
	const FGuid ErasedLine = Private::AddFreeLine(Scene, FVector2f(0.f, 10.f), FVector2f(100.f, 10.f), 10.f, 1);
	const FGuid MissedLine = Private::AddFreeLine(Scene, FVector2f(0.f, 50.f), FVector2f(100.f, 50.f), 10.f, 2);
	const FGuid TappedLine = Private::AddFreeLine(Scene, FVector2f(0.f, 90.f), FVector2f(100.f, 90.f), 10.f, 3);
	const FGuid SmallTappedLine = Private::AddFreeLine(Scene, FVector2f(0.f, 130.f), FVector2f(100.f, 130.f), 10.f, 4);

	Private::Erase(Scene, { FVector2f(-20.f, 10.f), FVector2f(120.f, 10.f) }, 40.f, { ErasedLine });

	Private::FBuiltScene Built;
	Built.Build(Scene);

	// Just off the corner of the line's bounds. The disk's box overlaps the bounds, but the disk erases none of the line.
	const FBox2f MissedBounds = Built.GeometryCache.Entries[Built.IndexOf(MissedLine)].Mesh.Bounds;
	constexpr float EraserRadius = 10.f;
	Private::Erase(Scene, { MissedBounds.Min - FVector2f(EraserRadius * 1.2f * UE_HALF_SQRT_2) }, EraserRadius * 2.f, { MissedLine });
	Built.BuildErase(Scene);

	// Returns whether every cell of the erased line is erased all over. Such cells list no segments.
	auto HasOnlyErasedCells = [&Built, &ErasedLine]()
		{
			const FGeometryPrimitiveErase* const Erase = Built.GeometryErase.Primitives[Built.IndexOf(ErasedLine)].Get();
			if (!Erase || !Erase->Entries.IsEmpty())
			{
				return false;
			}
			for (int32 CellIndex = 0; CellIndex < Erase->Width * Erase->Height; ++CellIndex)
			{
				if (!Erase->IsCellErased(CellIndex))
				{
					return false;
				}
			}
			return true;
		};

	bool bResult = true;
	bResult &= TestTrue(TEXT("A line erased all over has only fully erased cells, which list no segments"), HasOnlyErasedCells());
	bResult &= TestTrue(TEXT("A line erased all over is fully erased"), Built.GeometryErase.PrimitiveEraseStates[Built.IndexOf(ErasedLine)] == EGeometryEraseState::Erased);
	bResult &= TestTrue(TEXT("A line that nothing erases is shown"), Built.GeometryErase.PrimitiveEraseStates[Built.IndexOf(MissedLine)] == EGeometryEraseState::Shown);

	// A sample on the edge of the line can land just past its bounds, for example through the rasterizer's snapping
	const FBox2f ErasedBounds = Built.GeometryCache.Entries[Built.IndexOf(ErasedLine)].Mesh.Bounds;
	bResult &= TestTrue(TEXT("Just past the corner of an erased line reads as erased"), Built.IsErasedAt(ErasedLine, ErasedBounds.Min - FVector2f(0.01f)));
	bResult &= TestTrue(TEXT("Just past the far corner too"), Built.IsErasedAt(ErasedLine, ErasedBounds.Max + FVector2f(0.01f)));

	Private::Erase(Scene, { FVector2f(-20.f, 12.f), FVector2f(120.f, 12.f) }, 40.f, { ErasedLine });
	Built.BuildErase(Scene);

	bResult &= TestTrue(TEXT("Erasing over the erased line keeps only fully erased cells"), HasOnlyErasedCells());

	// As thin as an eraser gets
	const FBox2f TappedBounds = Built.GeometryCache.Entries[Built.IndexOf(TappedLine)].Mesh.Bounds;
	const FVector2f TapPoint = TappedBounds.Min + FVector2f(50.25f, 5.25f);
	Private::Erase(Scene, { TapPoint }, 0.5f, { TappedLine });
	Built.BuildErase(Scene);

	bResult &= TestTrue(TEXT("The thinnest tap still erases"), Built.IsErasedAt(TappedLine, TapPoint));

	// Away from the corners of the line's triangles and of its cells, which are 4 wide from the corner of the bounds
	const FBox2f SmallTappedBounds = Built.GeometryCache.Entries[Built.IndexOf(SmallTappedLine)].Mesh.Bounds;
	const FVector2f SmallTapPoint = SmallTappedBounds.Min + FVector2f(70.4f, 5.2f);
	Private::Erase(Scene, { SmallTapPoint }, 0.5f, { SmallTappedLine });
	Built.BuildErase(Scene);

	bResult &= TestTrue(TEXT("A small tap away from the corners still erases"), Built.IsErasedAt(SmallTappedLine, SmallTapPoint));
	bResult &= TestTrue(TEXT("A line with a small tap has erased parts, so drawing tests it at each sample")
		, Built.GeometryErase.PrimitiveEraseStates[Built.IndexOf(SmallTappedLine)] == EGeometryEraseState::Any);

	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleErasersNarrowingTest, "VirtualProduction.Doodle.Erasers.Narrowing", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleErasersNarrowingTest::RunTest(const FString& InParameters)
{
	FDoodleScene Scene;
	const FGuid Line = Private::AddFreeLine(Scene, FVector2f(0.f, 50.f), FVector2f(100.f, 50.f), 100.f, 1);

	Private::FBuiltScene Built;
	Built.Build(Scene);

	// Cells are 4 wide from the corner of the bounds. The path starts below a cell.
	// Near the cell's middle the path is much narrower than near the cell's corner.
	const FVector2f CellCorner = Built.GeometryCache.Entries[Built.IndexOf(Line)].Mesh.Bounds.Min + FVector2f(40.f, 40.f);
	const FVector2f Start = CellCorner + FVector2f(0.5f, -9.8f);
	const FVector2f End = Start + FVector2f(7.f, 0.f);
	constexpr float BrushRadius = 10.f;
	constexpr float EndScale = 0.05f;
	const FErasePath Path
		{
			.PrimitiveId = Line,
			.Points = { Start, End },
			.Scales = { 1.f, EndScale },
		};
	ErasePrimitives(Scene, FGuid::NewGuid(), MakeArrayView(&Path, 1), FEraserStyle{ .Size = BrushRadius * 2.f });
	Built.BuildErase(Scene);

	// Everywhere within the radius at the closest point of the path, clear of the edge
	constexpr float Step = 0.1f;
	constexpr int32 StepCount = 240;
	bool bErasedUnderPath = true;
	for (int32 StepY = 0; StepY <= StepCount; ++StepY)
	{
		for (int32 StepX = 0; StepX <= StepCount; ++StepX)
		{
			const FVector2f Point = Start + FVector2f(static_cast<float>(StepX), static_cast<float>(StepY)) * Step - FVector2f(BrushRadius + 2.f);
			const float Alpha = FMath::Clamp((Point.X - Start.X) / (End.X - Start.X), 0.f, 1.f);
			const float Radius = BrushRadius * FMath::Lerp(1.f, EndScale, Alpha);
			if (FVector2f::Distance(Point, FMath::Lerp(Start, End, Alpha)) < Radius - 0.01f)
			{
				bErasedUnderPath &= Built.IsErasedAt(Line, Point);
			}
		}
	}
	return TestTrue(TEXT("Erased everywhere under a path that narrows quickly"), bErasedUnderPath);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleErasersThinGapTest, "VirtualProduction.Doodle.Erasers.ThinGap", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleErasersThinGapTest::RunTest(const FString& InParameters)
{
	FDoodleScene Scene;
	const FGuid Line = Private::AddFreeLine(Scene, FVector2f(0.f, 50.f), FVector2f(100.f, 50.f), 100.f, 1);

	Private::FBuiltScene Built;
	Built.Build(Scene);

	// Two erasers cover all of the line but a gap across it, far thinner than a pixel. It is away from the borders of the cells, which are 4 wide.
	const FBox2f Bounds = Built.GeometryCache.Entries[Built.IndexOf(Line)].Mesh.Bounds;
	const float GapBottom = Bounds.Min.Y + 50.37f;
	const float GapTop = GapBottom + 0.02f;

	constexpr float EraserRadius = 300.f;
	const float Left = Bounds.Min.X - EraserRadius;
	const float Right = Bounds.Max.X + EraserRadius;

	Private::Erase(Scene, { FVector2f(Left, GapBottom - EraserRadius), FVector2f(Right, GapBottom - EraserRadius) }, EraserRadius * 2.f, { Line });
	Private::Erase(Scene, { FVector2f(Left, GapTop + EraserRadius), FVector2f(Right, GapTop + EraserRadius) }, EraserRadius * 2.f, { Line });

	Built.BuildErase(Scene);

	const FVector2f GapPoint(Bounds.Min.X + 70.21f, 0.5f * (GapBottom + GapTop));

	bool bResult = true;
	bResult &= TestFalse(TEXT("The gap between the erasers is shown"), Built.IsErasedAt(Line, GapPoint));
	bResult &= TestTrue(TEXT("The line with a gap is both shown and erased"), Built.GeometryErase.PrimitiveEraseStates[Built.IndexOf(Line)] == EGeometryEraseState::Any);
	bResult &= TestTrue(TEXT("A marquee around the whole line selects it"), Built.GetPrimitivesIn(Bounds.ExpandBy(10.f)).Contains(Line));
	bResult &= TestTrue(TEXT("Clicking the gap selects the line"), Built.GetPrimitivesAt(GapPoint).Contains(Line));
	bResult &= TestTrue(TEXT("An eraser over the gap finds the line"), Built.GetPrimitivesIn(FBox2f::BuildAABB(GapPoint + FVector2f(0.f, 6.f), FVector2f(10.f))).Contains(Line));
	bResult &= TestFalse(TEXT("Clicking next to the gap doesn't select the line"), Built.GetPrimitivesAt(GapPoint + FVector2f(0.f, 10.f)).Contains(Line));

	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleErasersAddedTest, "VirtualProduction.Doodle.Erasers.Added", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleErasersAddedTest::RunTest(const FString& InParameters)
{
	FDoodleScene Scene;

	// A line wide enough for its erase data to have several cells
	const FGuid WideLine = Private::AddFreeLine(Scene, FVector2f(0.f, 50.f), FVector2f(300.f, 50.f), 100.f, 1);
	const FGuid OtherLine = Private::AddFreeLine(Scene, FVector2f(0.f, 200.f), FVector2f(100.f, 200.f), 10.f, 2);

	Private::Erase(Scene, { FVector2f(20.f, 20.f), FVector2f(150.f, 80.f) }, 10.f, { WideLine });

	Private::FBuiltScene Built;
	Built.Build(Scene);

	// The erase data built on top of the last build has to match a build from nothing
	auto MatchesNewBuild = [this, &Scene, &Built](const TCHAR* InWhat)
		{
			Private::FBuiltScene NewBuild;
			NewBuild.Build(Scene);

			auto IsSamePoint = [](const FGeometryErasePoint& InA, const FGeometryErasePoint& InB)
				{
					return InA.Position == InB.Position && InA.Radius == InB.Radius && InA.Stroke == InB.Stroke;
				};

			auto IsSameStroke = [](const FEraserTip& InA, const FEraserTip& InB)
				{
					return InA.Opacity == InB.Opacity && InA.Hardness == InB.Hardness;
				};

			const FGeometrySceneErase& Added = Built.GeometryErase;
			const FGeometrySceneErase& New = NewBuild.GeometryErase;
			bool bSame = Added.PrimitiveEraseStates == New.PrimitiveEraseStates
				&& Added.Primitives.Num() == New.Primitives.Num();

			for (int32 PrimitiveIndex = 0; bSame && PrimitiveIndex < Added.Primitives.Num(); ++PrimitiveIndex)
			{
				const FGeometryPrimitiveErase* const AddedErase = Added.Primitives[PrimitiveIndex].Get();
				const FGeometryPrimitiveErase* const NewErase = New.Primitives[PrimitiveIndex].Get();
				bSame = (AddedErase == nullptr) == (NewErase == nullptr);
				if (bSame && AddedErase)
				{
					bSame = Algo::Compare(AddedErase->Points, NewErase->Points, IsSamePoint)
						&& Algo::Compare(AddedErase->Strokes, NewErase->Strokes, IsSameStroke)
						&& AddedErase->Origin == NewErase->Origin
						&& AddedErase->CellSize == NewErase->CellSize
						&& AddedErase->Width == NewErase->Width
						&& AddedErase->Height == NewErase->Height
						&& AddedErase->CellStarts == NewErase->CellStarts
						&& AddedErase->Entries == NewErase->Entries;
				}
			}
			return TestTrue(InWhat, bSame);
		};

	bool bResult = true;

	// Across the first eraser
	Private::Erase(Scene, { FVector2f(100.f, 20.f), FVector2f(100.f, 80.f) }, 10.f, { WideLine });
	Built.BuildErase(Scene);
	bResult &= MatchesNewBuild(TEXT("Adding an eraser gives the same erase data as building it from every eraser"));

	const FDoodleScene SceneBefore = Scene;

	Private::Erase(Scene, { FVector2f(60.f, 20.f), FVector2f(60.f, 80.f) }, FEraserStyle{ .Size = 10.f, .Tip = { .Opacity = 0.5f, .Hardness = 0.5f } }, { WideLine });
	Built.BuildErase(Scene);
	bResult &= MatchesNewBuild(TEXT("Adding a soft eraser gives the same erase data too"));

	// Many erasers over the same cells, one at a time
	for (int32 StrokeIndex = 0; StrokeIndex < 6; ++StrokeIndex)
	{
		const float X = 64.f + 4.f * static_cast<float>(StrokeIndex);
		Private::Erase(Scene, { FVector2f(X, 20.f), FVector2f(X, 80.f) }, 10.f, { WideLine });
		Built.BuildErase(Scene);
	}
	bResult &= MatchesNewBuild(TEXT("Adding many erasers over the same cells gives the same erase data too"));

	// Many soft erasers over the same cells, one at a time
	for (int32 StrokeIndex = 0; StrokeIndex < 6; ++StrokeIndex)
	{
		const float X = 104.f + 4.f * static_cast<float>(StrokeIndex);
		Private::Erase(Scene, { FVector2f(X, 20.f), FVector2f(X, 80.f) }, FEraserStyle{ .Size = 10.f, .Tip = { .Opacity = 0.5f, .Hardness = 0.5f } }, { WideLine });
		Built.BuildErase(Scene);
	}
	bResult &= MatchesNewBuild(TEXT("Adding many soft erasers over the same cells gives the same erase data too"));

	// Wide enough to erase all of cells the earlier erasers reached
	Private::Erase(Scene, { FVector2f(40.f, 50.f), FVector2f(80.f, 50.f) }, 120.f, { WideLine });
	Built.BuildErase(Scene);
	bResult &= MatchesNewBuild(TEXT("Adding a wide eraser over the others gives the same erase data too"));

	// Thinner than the others
	Private::Erase(Scene, { FVector2f(200.f, 50.f), FVector2f(260.f, 50.f) }, 4.f, { WideLine });
	Built.BuildErase(Scene);
	bResult &= MatchesNewBuild(TEXT("Adding a thinner eraser gives the same erase data too"));

	Private::Erase(Scene, { FVector2f(270.f, 50.f), FVector2f(290.f, 50.f) }, FEraserStyle{ .Size = 4.f, .Tip = { .Opacity = 0.5f, .Hardness = 0.5f } }, { WideLine });
	Built.BuildErase(Scene);
	bResult &= MatchesNewBuild(TEXT("Adding a thinner soft eraser gives the same erase data too"));

	Private::Erase(Scene, { FVector2f(50.f, 190.f), FVector2f(50.f, 210.f) }, 10.f, { OtherLine });
	Built.BuildErase(Scene);
	bResult &= MatchesNewBuild(TEXT("Erasing another line gives the same erase data too"));
	bResult &= TestTrue(TEXT("The other line is erased under its eraser"), Built.IsErasedAt(OtherLine, FVector2f(50.f, 200.f)));

	// Removes the last erasers
	Scene = SceneBefore;
	Built.BuildErase(Scene);
	bResult &= MatchesNewBuild(TEXT("Removing the last erasers gives the same erase data too"));

	// Changing a line's geometry builds its cache entry anew, which has to get the erase data back
	Scene.FreeLines.SetPoints(Scene.FreeLines.GetPrimitiveIds().IndexOfByKey(WideLine), { FVector2f(0.f, 50.f), FVector2f(400.f, 50.f) });
	Scene.MarkDirty();
	Built.Build(Scene);
	bResult &= TestTrue(TEXT("A line whose geometry changed stays erased"), Built.IsErasedAt(WideLine, FVector2f(100.f, 50.f)));

	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleErasersPartialTest, "VirtualProduction.Doodle.Erasers.Partial", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleErasersPartialTest::RunTest(const FString& InParameters)
{
	FDoodleScene Scene;
	const FGuid Line = Private::AddFreeLine(Scene, FVector2f(0.f, 10.f), FVector2f(200.f, 10.f), 10.f, 1);

	// Across the line, at half opacity with a hard edge
	const FEraserStyle HalfStyle{ .Size = 20.f, .Tip = { .Opacity = 0.5f } };
	Private::Erase(Scene, { FVector2f(50.f, 0.f), FVector2f(50.f, 20.f) }, HalfStyle, { Line });

	Private::FBuiltScene Built;
	Built.Build(Scene);

	constexpr float Tolerance = 0.01f;
	bool bResult = TestEqual(TEXT("A stroke at half opacity leaves half of the line"), Built.GetVisibilityAt(Line, FVector2f(50.f, 10.f)), 0.5f, Tolerance);
	bResult &= TestEqual(TEXT("Away from the stroke the line is whole"), Built.GetVisibilityAt(Line, FVector2f(100.f, 10.f)), 1.f, Tolerance);
	bResult &= TestFalse(TEXT("A partly erased spot isn't fully erased"), Built.IsErasedAt(Line, FVector2f(50.f, 10.f)));
	bResult &= TestTrue(TEXT("A partly erased spot can still be selected"), Built.GetPrimitivesAt(FVector2f(50.f, 10.f)).Contains(Line));

	// Along the line, over the first stroke
	Private::Erase(Scene, { FVector2f(40.f, 10.f), FVector2f(60.f, 10.f) }, HalfStyle, { Line });

	// Goes back over itself
	Private::Erase(Scene, { FVector2f(150.f, 10.f), FVector2f(180.f, 10.f), FVector2f(155.f, 10.f) }, HalfStyle, { Line });
	Built.BuildErase(Scene);

	bResult &= TestEqual(TEXT("Two strokes over one spot leave a quarter"), Built.GetVisibilityAt(Line, FVector2f(50.f, 10.f)), 0.25f, Tolerance);
	bResult &= TestEqual(TEXT("Where only the second stroke is, half is left"), Built.GetVisibilityAt(Line, FVector2f(65.f, 10.f)), 0.5f, Tolerance);
	bResult &= TestEqual(TEXT("A stroke that goes back over itself doesn't erase more"), Built.GetVisibilityAt(Line, FVector2f(165.f, 10.f)), 0.5f, Tolerance);

	// One drag that crosses the line twice gives it two paths with the drag's id
	const FErasePath CrossingPaths[] =
		{
			{ .PrimitiveId = Line, .Points = { FVector2f(90.f, 0.f), FVector2f(90.f, 20.f) } },
			{ .PrimitiveId = Line, .Points = { FVector2f(85.f, 20.f), FVector2f(95.f, 0.f) } },
		};
	ErasePrimitives(Scene, FGuid::NewGuid(), MakeArrayView(CrossingPaths), HalfStyle);
	Built.BuildErase(Scene);

	bResult &= TestEqual(TEXT("Where two paths of one drag overlap, they erase as one stroke"), Built.GetVisibilityAt(Line, FVector2f(90.f, 10.f)), 0.5f, Tolerance);

	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleErasersSoftTest, "VirtualProduction.Doodle.Erasers.Soft", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleErasersSoftTest::RunTest(const FString& InParameters)
{
	FDoodleScene Scene;
	const FGuid Line = Private::AddFreeLine(Scene, FVector2f(0.f, 50.f), FVector2f(300.f, 50.f), 60.f, 1);

	// A dot of radius 10 that erases fully out to half its radius, then fades out to its edge
	Private::Erase(Scene, { FVector2f(50.f, 50.f) }, FEraserStyle{ .Size = 20.f, .Tip = { .Hardness = 0.5f } }, { Line });

	// A dot that fades out from its middle
	Private::Erase(Scene, { FVector2f(150.f, 50.f) }, FEraserStyle{ .Size = 20.f, .Tip = { .Hardness = 0.f } }, { Line });

	// A thin hard dot, away from the soft strokes
	Private::Erase(Scene, { FVector2f(290.f, 50.f) }, 2.f, { Line });

	Private::FBuiltScene Built;
	Built.Build(Scene);

	constexpr float Tolerance = 0.02f;
	bool bResult = TestTrue(TEXT("The full-opacity middle is fully erased"), Built.IsErasedAt(Line, FVector2f(50.f, 50.f)));
	bResult &= TestFalse(TEXT("The full-opacity middle can't be selected"), Built.GetPrimitivesAt(FVector2f(50.f, 50.f)).Contains(Line));
	bResult &= TestEqual(TEXT("Halfway through the fade, half of the line is left"), Built.GetVisibilityAt(Line, FVector2f(57.5f, 50.f)), 0.5f, Tolerance);
	bResult &= TestTrue(TEXT("Where it fades, the line can still be selected"), Built.GetPrimitivesAt(FVector2f(57.5f, 50.f)).Contains(Line));
	bResult &= TestEqual(TEXT("Past the edge the line is whole"), Built.GetVisibilityAt(Line, FVector2f(61.f, 50.f)), 1.f, Tolerance);

	// With no hardness, it erases fully only exactly on its path
	bResult &= TestFalse(TEXT("Without a full-opacity middle, nothing next to the path is fully erased"), Built.IsErasedAt(Line, FVector2f(151.f, 50.f)));
	bResult &= TestEqual(TEXT("It fades out from its middle"), Built.GetVisibilityAt(Line, FVector2f(155.f, 50.f)), 0.5f, Tolerance);

	Private::Erase(Scene, { FVector2f(230.f, 0.f), FVector2f(230.f, 100.f) }, FEraserStyle{ .Size = 100.f, .Tip = { .Opacity = 0.5f, .Hardness = 0.5f } }, { Line });
	Built.BuildErase(Scene);

	// Its radius is 50 and its hardness 0.5, so it fades from 25 to 50 away from its path. At 37.5 away, it hides a quarter of the line.
	bResult &= TestEqual(TEXT("Halfway through a wide soft stroke's fade, three quarters of the line are left"), Built.GetVisibilityAt(Line, FVector2f(267.5f, 50.f)), 0.75f, Tolerance);

	return bResult;
}

} // Tests
} // UE::Doodle

#endif // WITH_DEV_AUTOMATION_TESTS
