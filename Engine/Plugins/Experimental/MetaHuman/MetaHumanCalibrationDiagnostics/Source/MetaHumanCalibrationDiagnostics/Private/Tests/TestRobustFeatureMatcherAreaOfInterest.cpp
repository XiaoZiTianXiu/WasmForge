// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UMetaHumanRobustFeatureMatcher.h"
#include "Utils/MetaHumanCalibrationDiagnosticsUtils.h"

#include "CaptureData.h"
#include "CameraCalibration.h"
#include "ImgMediaSource.h"

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::MetaHuman::Private::RobustFeatureMatcherAreaOfInterestTestUtils
{

FMetaHumanAreaOfInterest MakeArea(double InLeft, double InTop, double InRight, double InBottom)
{
	FMetaHumanAreaOfInterest Area;
	Area.TopLeft = FVector2D(InLeft, InTop);
	Area.BottomRight = FVector2D(InRight, InBottom);
	return Area;
}

/** Four points seen by two cameras; camera B sees each point 1000 px to the right of camera A. */
FDetectedFeatures MakeFeatures()
{
	FDetectedFeatures Features;
	Features.FrameIndex = 0;

	FCameraPoints CameraA;
	FCameraPoints CameraB;
	for (const double Coordinate : { 10.0, 50.0, 90.0, 200.0 })
	{
		Features.Points3d.Add(FVector(Coordinate, Coordinate, Coordinate));
		CameraA.Points.Add(FVector2D(Coordinate, Coordinate));
		CameraB.Points.Add(FVector2D(Coordinate + 1000.0, Coordinate));
	}

	Features.CameraPoints = { CameraA, CameraB };
	Features.Points3dReprojected = { CameraA, CameraB };
	return Features;
}

}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRobustFeatureMatcherAreaOfInterest_GetAreas,
	"MetaHuman.Calibration.Diagnostics.FeatureMatcher.AreaOfInterest.GetAreas",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)

bool FRobustFeatureMatcherAreaOfInterest_GetAreas::RunTest(const FString& InParameters)
{
	using namespace UE::MetaHuman::CalibrationDiagnostics;
	using namespace UE::MetaHuman::Private::RobustFeatureMatcherAreaOfInterestTestUtils;

	const TOptional<TArray<TOptional<FBox2D>>> NoAreas = GetAreasOfInterest({});
	TestTrue(TEXT("No areas is valid"), NoAreas.IsSet() && NoAreas->IsEmpty());

	const TOptional<TArray<TOptional<FBox2D>>> Areas = GetAreasOfInterest({ MakeArea(0, 0, 0, 0), MakeArea(10, 20, 30, 40) });
	if (TestTrue(TEXT("A zero-size and a normal area are valid"), Areas.IsSet() && Areas->Num() == 2))
	{
		TestFalse(TEXT("A zero-size area means the full frame"), (*Areas)[0].IsSet());
		TestTrue(TEXT("A normal area becomes its box"), (*Areas)[1].IsSet() && (*Areas)[1].GetValue() == FBox2D(FVector2D(10, 20), FVector2D(30, 40)));
	}

	AddExpectedError(TEXT("Area of interest 0 is inverted"), EAutomationExpectedErrorFlags::Contains, 2);
	TestFalse(TEXT("An area inverted horizontally is rejected"), GetAreasOfInterest({ MakeArea(30, 20, 10, 40) }).IsSet());
	TestFalse(TEXT("An area with no height is rejected"), GetAreasOfInterest({ MakeArea(10, 20, 30, 20) }).IsSet());

	AddExpectedError(TEXT("Found 3 areas of interest"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("More areas than cameras are rejected"), GetAreasOfInterest({ MakeArea(0, 0, 1, 1), MakeArea(0, 0, 1, 1), MakeArea(0, 0, 1, 1) }).IsSet());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRobustFeatureMatcherAreaOfInterest_KeepPoints,
	"MetaHuman.Calibration.Diagnostics.FeatureMatcher.AreaOfInterest.KeepPoints",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)

bool FRobustFeatureMatcherAreaOfInterest_KeepPoints::RunTest(const FString& InParameters)
{
	using namespace UE::MetaHuman::CalibrationDiagnostics;
	using namespace UE::MetaHuman::Private::RobustFeatureMatcherAreaOfInterestTestUtils;

	{
		FDetectedFeatures Features = MakeFeatures();
		KeepPointsInAreasOfInterest({ FBox2D(FVector2D(0, 0), FVector2D(100, 100)), {} }, Features);

		TestEqual(TEXT("Camera A's area keeps the three points inside it"), Features.Points3d.Num(), 3);
		TestEqual(TEXT("Camera A points"), Features.CameraPoints[0].Points.Num(), 3);
		TestEqual(TEXT("Camera B points"), Features.CameraPoints[1].Points.Num(), 3);
		TestEqual(TEXT("Camera A reprojected points"), Features.Points3dReprojected[0].Points.Num(), 3);
		TestEqual(TEXT("Camera B reprojected points"), Features.Points3dReprojected[1].Points.Num(), 3);
		TestEqual(TEXT("The point outside is the one removed"), Features.Points3d.Last(), FVector(90, 90, 90));
	}

	{
		FDetectedFeatures Features = MakeFeatures();
		KeepPointsInAreasOfInterest({ FBox2D(FVector2D(0, 0), FVector2D(100, 100)), FBox2D(FVector2D(1000, 0), FVector2D(1070, 100)) }, Features);

		TestEqual(TEXT("A point must be inside every camera's area"), Features.Points3d.Num(), 2);
		TestTrue(TEXT("Camera B keeps the same points"), Features.CameraPoints[1].Points == TArray<FVector2D>{ FVector2D(1010, 10), FVector2D(1050, 50) });
	}

	{
		FDetectedFeatures Features = MakeFeatures();
		KeepPointsInAreasOfInterest({ FBox2D(FVector2D(500, 500), FVector2D(600, 600)) }, Features);

		TestEqual(TEXT("An area with no points in it leaves none"), Features.Points3d.Num(), 0);
		TestFalse(TEXT("Features with no points are not valid"), Features.IsValid());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRobustFeatureMatcherAreaOfInterest_InitRejectsInvertedArea,
	"MetaHuman.Calibration.Diagnostics.FeatureMatcher.AreaOfInterest.InitRejectsInvertedArea",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)

bool FRobustFeatureMatcherAreaOfInterest_InitRejectsInvertedArea::RunTest(const FString& InParameters)
{
	using namespace UE::MetaHuman::Private::RobustFeatureMatcherAreaOfInterestTestUtils;

	UFootageCaptureData* CaptureData = NewObject<UFootageCaptureData>();
	CaptureData->ImageSequences.Add(NewObject<UImgMediaSource>(CaptureData));
	CaptureData->ImageSequences.Add(NewObject<UImgMediaSource>(CaptureData));

	UMetaHumanCalibrationDiagnosticsOptions* Options = NewObject<UMetaHumanCalibrationDiagnosticsOptions>();
	Options->CameraCalibration = NewObject<UCameraCalibration>();
	Options->AreaOfInterestsForCameras = { MakeArea(0, 0, 100, 100), MakeArea(100, 100, 0, 0) };

	UMetaHumanRobustFeatureMatcher* Matcher = NewObject<UMetaHumanRobustFeatureMatcher>();

	AddExpectedError(TEXT("Area of interest 1 is inverted"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Init fails for an inverted area"), Matcher->Init(CaptureData, Options));

	AddExpectedError(TEXT("Feature matcher isn't initialized"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("A failed Init leaves the matcher uninitialized"), Matcher->DetectFeatures(0));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
