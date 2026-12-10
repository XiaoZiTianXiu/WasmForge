// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "DoodleScene.h"
#include "DoodleView.h"
#include "Geometry/DoodleGeoCoverage.h"
#include "Math/IntPoint.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Primitives/DoodleArrow.h"
#include "Primitives/DoodleFreeLine.h"
#include "Primitives/DoodleLine.h"
#include "Primitives/DoodleRectangle.h"

namespace UE::Doodle::Tests
{
namespace Private
{
namespace
{

/** Returns the points of an arc around the given center, from the start angle to the end angle */
TArray<FVector2f> MakeArc(FVector2f InCenter, float InRadius, float InStartAngle, float InEndAngle)
{
	constexpr int32 SegmentCount = 64;

	TArray<FVector2f> Points;
	Points.Reserve(SegmentCount + 1);
	for (int32 Index = 0; Index <= SegmentCount; ++Index)
	{
		const float Angle = FMath::Lerp(InStartAngle, InEndAngle, static_cast<float>(Index) / static_cast<float>(SegmentCount));
		Points.Add(InCenter + FVector2f(FMath::Cos(Angle), FMath::Sin(Angle)) * InRadius);
	}
	return Points;
}

/** Makes a transform that maps view box space onto a target one to one */
FViewTransform MakeIdentityTransform()
{
	return FViewTransform(FViewTransform::FDirectArguments
		{
			.ViewBox = { .Position = FVector2f::ZeroVector, .Size = FVector2f(1920.f, 1080.f) },
		});
}

/** Finds the pixels that the coverage covers on its own, without other coverages */
FPixelMask RasterizeAlone(const FPrimitiveCoverage& InCoverage, const FViewTransform& InTransform, FIntPoint InTargetSize, bool& bOutCoversInside)
{
	TArray<bool> CoversInside;
	TArray<FPixelMask> Masks = RasterizeCoverages(MakeArrayView(&InCoverage, 1), InTransform, InTargetSize, CoversInside);
	bOutCoversInside = CoversInside[0];
	return MoveTemp(Masks[0]);
}

/** A free line, and the points that its coverage must and must not cover */
struct FTestFreeLine
{
	const TCHAR* Name = nullptr;
	TArray<FVector2f> Points;
	TArray<FIntPoint> Covered;
	TArray<FIntPoint> NotCovered;
	bool bCoversInside = false;
};

} // Anonymous namespace
} // Private

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleCoverageFreeLineInsideTest, "VirtualProduction.Doodle.Coverage.FreeLineInside", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleCoverageFreeLineInsideTest::RunTest(const FString& InParameters)
{
	TArray<Private::FTestFreeLine> FreeLines;

	FreeLines.Add(
		{
			.Name = TEXT("A circle whose ends almost meet"),
			.Points = Private::MakeArc(FVector2f(100.f, 100.f), 50.f, 0.f, UE_TWO_PI * 0.97f),
			.Covered = { FIntPoint(100, 100) },
			.NotCovered = { FIntPoint(100, 200) },
			.bCoversInside = true,
		});

	// The last segment crosses the first one at (300, 300), which closes the 50 by 100 loop between them
	FreeLines.Add(
		{
			.Name = TEXT("A line that crosses itself"),
			.Points = { FVector2f(250.f, 300.f), FVector2f(350.f, 300.f), FVector2f(350.f, 400.f), FVector2f(300.f, 400.f), FVector2f(300.f, 250.f) },
			.Covered = { FIntPoint(325, 350) },
			.NotCovered = { FIntPoint(275, 350) },
			.bCoversInside = true,
		});

	// Each loop closes where the line passes a point again. That point is not an end of the line.
	{
		TArray<FVector2f> Points = Private::MakeArc(FVector2f(500.f, 100.f), 40.f, -UE_HALF_PI, UE_PI + UE_HALF_PI);
		Points.Append(Private::MakeArc(FVector2f(600.f, 100.f), 40.f, -UE_HALF_PI, UE_PI + UE_HALF_PI));
		FreeLines.Add(
			{
				.Name = TEXT("A line with two loops side by side"),
				.Points = MoveTemp(Points),
				.Covered = { FIntPoint(500, 100), FIntPoint(600, 100) },
				.NotCovered = { FIntPoint(550, 130) },
				.bCoversInside = true,
			});
	}

	FreeLines.Add(
		{
			.Name = TEXT("A circle drawn twice"),
			.Points = Private::MakeArc(FVector2f(800.f, 100.f), 50.f, 0.f, UE_TWO_PI * 2.f),
			.Covered = { FIntPoint(800, 100) },
			.bCoversInside = true,
		});

	FreeLines.Add(
		{
			.Name = TEXT("A circle that the edge of the target cuts through"),
			.Points = Private::MakeArc(FVector2f(10.f, 500.f), 50.f, 0.f, UE_TWO_PI),
			.Covered = { FIntPoint(10, 500) },
			.bCoversInside = true,
		});

	FreeLines.Add(
		{
			.Name = TEXT("A circle far around the whole target"),
			.Points = Private::MakeArc(FVector2f(960.f, 540.f), 1.0e5f, 0.f, UE_TWO_PI),
			.Covered = { FIntPoint(960, 540), FIntPoint(0, 0) },
			.bCoversInside = true,
		});

	FreeLines.Add(
		{
			.Name = TEXT("A straight line"),
			.Points = { FVector2f(100.f, 800.f), FVector2f(150.f, 800.f), FVector2f(200.f, 800.f) },
			.NotCovered = { FIntPoint(150, 820) },
		});

	FreeLines.Add(
		{
			.Name = TEXT("Half a circle"),
			.Points = Private::MakeArc(FVector2f(400.f, 800.f), 50.f, 0.f, UE_PI),
			.NotCovered = { FIntPoint(400, 820) },
		});

	// The far points don't fit in an int32. Walking every pixel to them would take very long.
	FreeLines.Add(
		{
			.Name = TEXT("A line to a point far away"),
			.Points = { FVector2f(100.f, 950.f), FVector2f(100.f, 1.0e10f), FVector2f(101.f, 1.0e10f) },
			.Covered = { FIntPoint(100, 1000) },
		});

	FDoodleScene Scene;
	TArray<FGuid> PrimitiveIds;
	PrimitiveIds.Reserve(FreeLines.Num());
	for (int32 Index = 0; Index < FreeLines.Num(); ++Index)
	{
		const int32 LineIndex = Scene.FreeLines.AddFreeLine(
			{
				.Stroke = { .Points = FreeLines[Index].Points },
				.BrushStyle = { .Size = 4.f },
				.Desc = { .DrawOrder = static_cast<uint32>(Index + 1) },
			});
		PrimitiveIds.Add(Scene.FreeLines.GetPrimitiveIds()[LineIndex]);
	}

	TArray<FPrimitiveCoverage> Coverages;
	bool bResult = TestTrue(TEXT("Every free line has a coverage"), BuildPrimitiveCoverages(Coverages, Scene, PrimitiveIds));
	if (!TestEqual(TEXT("There is one coverage per free line"), Coverages.Num(), FreeLines.Num()))
	{
		return false;
	}

	const FViewTransform Transform = Private::MakeIdentityTransform();
	const FIntPoint TargetSize(1920, 1080);
	for (int32 Index = 0; Index < FreeLines.Num(); ++Index)
	{
		const Private::FTestFreeLine& Case = FreeLines[Index];

		bool bCoversInside = false;
		const FPixelMask Mask = Private::RasterizeAlone(Coverages[Index], Transform, TargetSize, bCoversInside);
		bResult &= TestEqual(*FString::Printf(TEXT("%s covers an inside"), Case.Name), bCoversInside, Case.bCoversInside);

		for (const FIntPoint& Pixel : Case.Covered)
		{
			bResult &= TestTrue(*FString::Printf(TEXT("%s covers (%d, %d)"), Case.Name, Pixel.X, Pixel.Y), Mask.IsCovered(Pixel));
		}
		for (const FIntPoint& Pixel : Case.NotCovered)
		{
			bResult &= TestFalse(*FString::Printf(TEXT("%s doesn't cover (%d, %d)"), Case.Name, Pixel.X, Pixel.Y), Mask.IsCovered(Pixel));
		}

		bResult &= TestTrue(*FString::Printf(TEXT("%s covers no pixel outside the target"), Case.Name)
			, FIntRect(FIntPoint::ZeroValue, TargetSize).Contains(Mask.Rect.Min) && Mask.Rect.Max.X <= TargetSize.X && Mask.Rect.Max.Y <= TargetSize.Y);
	}
	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleCoverageSharedInsideTest, "VirtualProduction.Doodle.Coverage.SharedInside", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleCoverageSharedInsideTest::RunTest(const FString& InParameters)
{
	FDoodleScene Scene;
	TArray<FGuid> PrimitiveIds;

	auto AddFreeLine = [&Scene, &PrimitiveIds](TArray<FVector2f> InPoints)
		{
			const int32 Index = Scene.FreeLines.AddFreeLine(
				{
					.Stroke = { .Points = MoveTemp(InPoints) },
					.BrushStyle = { .Size = 4.f },
					.Desc = { .DrawOrder = static_cast<uint32>(PrimitiveIds.Num() + 1) },
				});
			return PrimitiveIds.Add(Scene.FreeLines.GetPrimitiveIds()[Index]);
		};

	auto AddLine = [&Scene, &PrimitiveIds](FVector2f InStart, FVector2f InEnd, float InBrushSize)
		{
			const int32 Index = Scene.Lines.AddLine(
				{
					.Start = InStart,
					.End = InEnd,
					.BrushStyle = { .Size = InBrushSize },
					.Desc = { .DrawOrder = static_cast<uint32>(PrimitiveIds.Num() + 1) },
				});
			return PrimitiveIds.Add(Scene.Lines.GetPrimitiveIds()[Index]);
		};

	// The left side of the box goes past its bottom and leaves a gap. The bridge closes the gap.
	const int32 OpenBox = AddFreeLine({ FVector2f(140.f, 300.f), FVector2f(300.f, 300.f), FVector2f(300.f, 100.f), FVector2f(100.f, 100.f), FVector2f(100.f, 400.f) });
	const int32 Bridge = AddFreeLine({ FVector2f(90.f, 300.f), FVector2f(120.f, 300.f), FVector2f(150.f, 300.f) });

	// The inner circle encloses its middle alone. The outer circle encloses the ring around it alone.
	const int32 OuterCircle = AddFreeLine(Private::MakeArc(FVector2f(600.f, 250.f), 100.f, 0.f, UE_TWO_PI));
	const int32 InnerCircle = AddFreeLine(Private::MakeArc(FVector2f(600.f, 250.f), 40.f, 0.f, UE_TWO_PI));

	// Four straight lines that cross at the corners of a box
	const int32 Sides[] =
		{
			AddLine(FVector2f(1190.f, 100.f), FVector2f(1410.f, 100.f), 4.f),
			AddLine(FVector2f(1190.f, 300.f), FVector2f(1410.f, 300.f), 4.f),
			AddLine(FVector2f(1200.f, 90.f), FVector2f(1200.f, 310.f), 4.f),
			AddLine(FVector2f(1400.f, 90.f), FVector2f(1400.f, 310.f), 4.f),
		};

	// The same box with lines much thinner than a pixel, whose triangles miss most pixel centers
	const int32 ThinSides[] =
		{
			AddLine(FVector2f(1490.f, 500.f), FVector2f(1710.f, 500.f), 0.2f),
			AddLine(FVector2f(1490.f, 700.f), FVector2f(1710.f, 700.f), 0.2f),
			AddLine(FVector2f(1500.f, 490.f), FVector2f(1500.f, 710.f), 0.2f),
			AddLine(FVector2f(1700.f, 490.f), FVector2f(1700.f, 710.f), 0.2f),
		};

	// The loop opens to the left past the edge of the target, and the closing line is all past the edge
	const int32 EdgeLoop = AddFreeLine({ FVector2f(-20.f, 500.f), FVector2f(100.f, 500.f), FVector2f(100.f, 600.f), FVector2f(-20.f, 600.f) });
	const int32 EdgeLine = AddLine(FVector2f(-10.f, 490.f), FVector2f(-10.f, 610.f), 4.f);

	const int32 Unrelated = AddLine(FVector2f(800.f, 800.f), FVector2f(900.f, 800.f), 4.f);

	TArray<FPrimitiveCoverage> Coverages;
	bool bResult = TestTrue(TEXT("Every primitive has a coverage"), BuildPrimitiveCoverages(Coverages, Scene, PrimitiveIds));
	if (!TestEqual(TEXT("There is one coverage per id"), Coverages.Num(), PrimitiveIds.Num()))
	{
		return false;
	}

	const FViewTransform Transform = Private::MakeIdentityTransform();
	const FIntPoint TargetSize(1920, 1080);

	bool bOpenBoxCoversInside = false;
	const FPixelMask OpenBoxAlone = Private::RasterizeAlone(Coverages[OpenBox], Transform, TargetSize, bOpenBoxCoversInside);
	bResult &= TestFalse(TEXT("An open box alone doesn't cover its middle"), bOpenBoxCoversInside || OpenBoxAlone.IsCovered(FIntPoint(200, 200)));

	TArray<bool> CoversInside;
	const TArray<FPixelMask> Masks = RasterizeCoverages(Coverages, Transform, TargetSize, CoversInside);
	if (!TestEqual(TEXT("There is one mask per coverage"), Masks.Num(), Coverages.Num()) || !TestEqual(TEXT("There is one flag per coverage"), CoversInside.Num(), Coverages.Num()))
	{
		return false;
	}

	for (const int32 Index : { OpenBox, Bridge })
	{
		bResult &= TestTrue(TEXT("A line that closes a box with another covers its middle"), CoversInside[Index] && Masks[Index].IsCovered(FIntPoint(200, 200)));
		bResult &= TestFalse(TEXT("A line that closes a box with another doesn't cover outside it"), Masks[Index].IsCovered(FIntPoint(200, 350)));
	}

	bResult &= TestTrue(TEXT("The outer circle covers the ring"), Masks[OuterCircle].IsCovered(FIntPoint(600, 320)));
	bResult &= TestFalse(TEXT("The inner circle doesn't cover the ring"), Masks[InnerCircle].IsCovered(FIntPoint(600, 320)));
	bResult &= TestTrue(TEXT("The inner circle covers its middle"), Masks[InnerCircle].IsCovered(FIntPoint(600, 250)));

	for (const int32 Index : Sides)
	{
		bResult &= TestTrue(TEXT("Each side of a box of straight lines covers its middle"), CoversInside[Index] && Masks[Index].IsCovered(FIntPoint(1300, 200)));
	}
	for (const int32 Index : ThinSides)
	{
		bResult &= TestTrue(TEXT("Each side of a box of lines thinner than a pixel covers its middle"), CoversInside[Index] && Masks[Index].IsCovered(FIntPoint(1600, 600)));
	}
	for (const int32 Index : { EdgeLoop, EdgeLine })
	{
		bResult &= TestTrue(TEXT("A line past the edge of the target that closes a loop with another covers its middle"), CoversInside[Index] && Masks[Index].IsCovered(FIntPoint(50, 550)));
	}

	bResult &= TestFalse(TEXT("A line that encloses nothing with the others covers no inside"), CoversInside[Unrelated]);
	bResult &= TestFalse(TEXT("A line that encloses nothing with the others doesn't cover their insides")
		, Masks[Unrelated].IsCovered(FIntPoint(200, 200)) || Masks[Unrelated].IsCovered(FIntPoint(1300, 200)));
	return bResult;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodleCoveragePrimitivesTest, "VirtualProduction.Doodle.Coverage.Primitives", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodleCoveragePrimitivesTest::RunTest(const FString& InParameters)
{
	FDoodleScene Scene;

	const int32 RectangleIndex = Scene.Rectangles.AddRectangle(
		{
			.Point = FVector2f(100.f, 100.f),
			.Size = FVector2f(200.f, 100.f),
			.BrushStyle = { .Size = 4.f },
			.Desc = { .DrawOrder = 1 },
		});

	const int32 ArrowIndex = Scene.Arrows.AddArrow(
		{
			.Start = FVector2f(500.f, 500.f),
			.End = FVector2f(600.f, 500.f),
			.BrushStyle = { .Size = 4.f },
			.Desc = { .DrawOrder = 2 },
		});

	const int32 LineIndex = Scene.Lines.AddLine(
		{
			.Start = FVector2f(800.f, 800.f),
			.End = FVector2f(900.f, 800.f),
			.BrushStyle = { .Size = 4.f },
			.Desc = { .DrawOrder = 3 },
		});

	const TArray<FGuid> PrimitiveIds =
		{
			Scene.Rectangles.GetPrimitiveIds()[RectangleIndex],
			Scene.Arrows.GetPrimitiveIds()[ArrowIndex],
			Scene.Lines.GetPrimitiveIds()[LineIndex],
		};

	TArray<FPrimitiveCoverage> Coverages;
	bool bResult = TestTrue(TEXT("Every primitive has a coverage"), BuildPrimitiveCoverages(Coverages, Scene, PrimitiveIds));
	if (!TestEqual(TEXT("There is one coverage per id"), Coverages.Num(), PrimitiveIds.Num()))
	{
		return false;
	}

	const FPrimitiveCoverage& Rectangle = Coverages[0];
	const FPrimitiveCoverage& Arrow = Coverages[1];
	const FPrimitiveCoverage& Line = Coverages[2];

	bResult &= TestEqual(TEXT("A rectangle covers its inside"), Rectangle.Inside.Num(), 4);
	bResult &= TestTrue(TEXT("An arrow points at its end"), Arrow.Tips.Num() == 1 && Arrow.Tips[0].Equals(FVector2f(600.f, 500.f)));
	bResult &= TestTrue(TEXT("A line has a path of its two points, and no inside and no tip"), Line.Path.Num() == 2 && Line.Inside.IsEmpty() && Line.Tips.IsEmpty());

	const FViewTransform Transform = Private::MakeIdentityTransform();
	const FIntPoint TargetSize(1920, 1080);

	// The rectangle is not filled, but it encloses its middle
	bool bRectangleCoversInside = false;
	const FPixelMask RectangleMask = Private::RasterizeAlone(Rectangle, Transform, TargetSize, bRectangleCoversInside);
	bResult &= TestTrue(TEXT("An unfilled rectangle covers an inside"), bRectangleCoversInside);
	bResult &= TestTrue(TEXT("The middle of an unfilled rectangle is covered"), RectangleMask.IsCovered(FIntPoint(200, 150)));
	bResult &= TestFalse(TEXT("Outside a rectangle is not covered"), RectangleMask.IsCovered(FIntPoint(400, 150)));

	// The inside is 200 by 100 pixels, and the border adds half the brush size around it
	const int32 RectangleCount = RectangleMask.GetCoveredCount();
	bResult &= TestTrue(TEXT("A rectangle covers its area and its border"), RectangleCount >= 200 * 100 && RectangleCount <= 205 * 105);

	const FPixelMask TipMask = RasterizeCoverageTips(Arrow, Transform, TargetSize);
	bResult &= TestTrue(TEXT("The tip of an arrow is covered"), TipMask.IsCovered(FIntPoint(600, 500)));
	bResult &= TestFalse(TEXT("The tail of an arrow is not around its tip"), TipMask.IsCovered(FIntPoint(500, 500)));

	bResult &= TestFalse(TEXT("An id the scene doesn't have has no coverage"), BuildPrimitiveCoverages(Coverages, Scene, TArray<FGuid>{ FGuid::NewGuid() }));
	return bResult;
}

} // UE::Doodle::Tests

#endif // WITH_DEV_AUTOMATION_TESTS
