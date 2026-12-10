// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "HolePunch/SUnrealCanvasPunchPlanPicture.h"

namespace UE::UnrealCanvasBridge::Tests::PunchPlan
{
	/** Where a point of the source (fractions of it) lands on a crop plan's
	 *  surface (fractions of it), placed as OnPaint places the picture. */
	FVector2f Lands(const FUnrealCanvasPunchPlan& Plan, const FVector2f& Surface, const FVector2f& SourcePoint)
	{
		FVector2f PictureSize;
		FSlateRenderTransform Transform;
		Plan.CropPicturePlacement(Surface, PictureSize, Transform);
		const FVector2f Pivot = PictureSize * 0.5f;
		const FVector2f OnSurface = (Surface - PictureSize) * 0.5f + Pivot + Transform.TransformPoint(SourcePoint * PictureSize - Pivot);
		return OnSurface / Surface;
	}

	FUnrealCanvasPunchPlan CropPlan(const float RotateDeg, const bool bFlipH, const bool bFlipV)
	{
		FUnrealCanvasPunchPlan Plan;
		Plan.bCropMode = true;
		Plan.RotateDeg = RotateDeg;
		Plan.bFlipH = bFlipH;
		Plan.bFlipV = bFlipV;
		return Plan;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchPlanCropTurns,
	"UnrealCanvas.HolePunch.PunchPlan.CropTurns",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchPlanCropTurns::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::PunchPlan;

	const TOptional<FUnrealCanvasPunchPlan> Parsed = FUnrealCanvasPunchPlan::Parse(
		TEXT("{\"mode\":\"crop\",\"crop\":[0.1,0.2,0.5,0.6],\"rotate\":90,\"flip\":[false,true]}"));
	if (!TestTrue(TEXT("a turned crop plan parses"), Parsed.IsSet()))
	{
		return false;
	}
	TestTrue(TEXT("crop mode"), Parsed->bCropMode);
	TestEqual(TEXT("rotate"), Parsed->RotateDeg, 90.0f);
	TestFalse(TEXT("flip h"), Parsed->bFlipH);
	TestTrue(TEXT("flip v"), Parsed->bFlipV);
	TestTrue(TEXT("the box is fractions of the surface"),
		Parsed->Crop.Min.Equals(FVector2f(0.1f, 0.2f)) && Parsed->Crop.Max.Equals(FVector2f(0.6f, 0.8f)));

	const FVector2f TopLeft(0.0f, 0.0f);
	const FVector2f TopRight(1.0f, 0.0f);
	const FVector2f Landscape(200.0f, 100.0f);
	const FVector2f Portrait(100.0f, 200.0f);
	const float Tolerance = 1e-3f;

	// An upright plan draws the source as it always did.
	TestTrue(TEXT("upright keeps the top left"), Lands(CropPlan(0.0f, false, false), Landscape, TopLeft).Equals(FVector2f(0.0f, 0.0f), Tolerance));
	TestTrue(TEXT("upright keeps the top right"), Lands(CropPlan(0.0f, false, false), Landscape, TopRight).Equals(FVector2f(1.0f, 0.0f), Tolerance));

	// A quarter turn clockwise fills a surface with the turned aspect.
	TestTrue(TEXT("90: the top left goes to the top right"), Lands(CropPlan(90.0f, false, false), Portrait, TopLeft).Equals(FVector2f(1.0f, 0.0f), Tolerance));
	TestTrue(TEXT("90: the top right goes to the bottom right"), Lands(CropPlan(90.0f, false, false), Portrait, TopRight).Equals(FVector2f(1.0f, 1.0f), Tolerance));
	TestTrue(TEXT("270: the top left goes to the bottom left"), Lands(CropPlan(270.0f, false, false), Portrait, TopLeft).Equals(FVector2f(0.0f, 1.0f), Tolerance));
	TestTrue(TEXT("180: the top left goes to the bottom right"), Lands(CropPlan(180.0f, false, false), Landscape, TopLeft).Equals(FVector2f(1.0f, 1.0f), Tolerance));

	// Flips act in the picture's own frame, before the turn.
	TestTrue(TEXT("flip h: the top left goes to the top right"), Lands(CropPlan(0.0f, true, false), Landscape, TopLeft).Equals(FVector2f(1.0f, 0.0f), Tolerance));
	TestTrue(TEXT("flip v then 90: the top left stays"), Lands(CropPlan(90.0f, false, true), Portrait, TopLeft).Equals(FVector2f(0.0f, 0.0f), Tolerance));
	TestTrue(TEXT("flip v then 90: the top right goes to the bottom left"), Lands(CropPlan(90.0f, false, true), Portrait, TopRight).Equals(FVector2f(0.0f, 1.0f), Tolerance));
	return true;
}

#endif
