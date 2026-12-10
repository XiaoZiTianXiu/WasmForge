// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UMetaHumanRobustFeatureMatcher.h"
#include "Utils/MetaHumanCalibrationDiagnosticsUtils.h"
#include "Utils/MetaHumanCalibrationErrorAnalysis.h"
#include "Utils/MetaHumanCalibrationErrorCalculator.h"

#include "CameraCalibration.h"
#include "CaptureData.h"
#include "ImgMediaSource.h"

#include "HAL/FileManager.h"
#include "IImageWrapperModule.h"
#include "Algo/AllOf.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "ToolsetCore/ToolsetProvider.h"

#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::MetaHuman::Private::DiagnoseCalibrationTestUtils
{

static constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

static bool ErrorHasLabel(const FString& InError, const TCHAR* InLabel)
{
	return InError.StartsWith(FString::Printf(TEXT("[%s]"), InLabel));
}

/** A stereo capture of grey frames under AutomationTransientDir: enough to pass the capture checks, not to match features. */
static UFootageCaptureData* MakeGreyStereoCapture(const FString& InBaseDir, int32 InNumFrames)
{
	IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));

	UFootageCaptureData* Capture = NewObject<UFootageCaptureData>();
	for (const TCHAR* CameraName : { TEXT("CameraA"), TEXT("CameraB") })
	{
		const FString SequenceDir = InBaseDir / CameraName;
		IFileManager::Get().MakeDirectory(*SequenceDir, true);
		for (int32 Index = 0; Index < InNumFrames; ++Index)
		{
			FImage Image;
			Image.Init(64, 48, ERawImageFormat::G8, EGammaSpace::sRGB);
			FMemory::Memset(Image.RawData.GetData(), 128, Image.RawData.Num());

			TArray64<uint8> CompressedPNG;
			if (!ImageWrapperModule.CompressImage(CompressedPNG, EImageFormat::PNG, Image)
				|| !FFileHelper::SaveArrayToFile(TArrayView64<const uint8>(CompressedPNG.GetData(), CompressedPNG.Num()), *(SequenceDir / FString::Printf(TEXT("frame_%04d.png"), Index))))
			{
				return nullptr;
			}
		}

		UImgMediaSource* Source = NewObject<UImgMediaSource>();
		Source->SetSequencePath(SequenceDir);
		Source->FrameRateOverride = FFrameRate(30, 1);
		Capture->ImageSequences.Add(Source);
	}
	return Capture;
}

/** Points along a row of 100 px grid cells; each reprojects InErrors[i] px to the right of where it was detected. */
static FCameraPoints MakeCameraPoints(double InY, const TArray<double>& InErrors, FCameraPoints& OutReprojected)
{
	FCameraPoints Detected;
	for (int32 Index = 0; Index < InErrors.Num(); ++Index)
	{
		const FVector2D Point(50.0 + 100.0 * Index, InY);
		Detected.Points.Add(Point);
		OutReprojected.Points.Add(Point + FVector2D(InErrors[Index], 0.0));
	}
	return Detected;
}

static FDetectedFeatures MakeFeatures(int32 InFrame, const TArray<double>& InErrorsA, const TArray<double>& InErrorsB)
{
	check(InErrorsA.Num() == InErrorsB.Num());

	FDetectedFeatures Features;
	Features.FrameIndex = InFrame;
	FCameraPoints ReprojectedA;
	FCameraPoints ReprojectedB;
	Features.CameraPoints = { MakeCameraPoints(50.0, InErrorsA, ReprojectedA), MakeCameraPoints(150.0, InErrorsB, ReprojectedB) };
	Features.Points3dReprojected = { ReprojectedA, ReprojectedB };
	for (int32 Index = 0; Index < InErrorsA.Num(); ++Index)
	{
		Features.Points3d.Add(FVector(Index, 0.0, 0.0));
	}
	return Features;
}

}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDiagnoseCalibration_Rejects,
	"MetaHuman.Calibration.Diagnostics.DiagnoseCalibration.Rejects",
	UE::MetaHuman::Private::DiagnoseCalibrationTestUtils::TestFlags)

bool FDiagnoseCalibration_Rejects::RunTest(const FString& InParameters)
{
	using namespace UE::MetaHuman::Private::DiagnoseCalibrationTestUtils;

	auto ExpectRejected = [this](const UMetaHumanDiagnoseCalibrationAsyncResult* InResult, const TCHAR* InLabel, const TCHAR* InContains, const TCHAR* InWhat)
	{
		TestTrue(FString::Printf(TEXT("%s settles at once with [%s] (got '%s')"), InWhat, InLabel, *InResult->Error), InResult->bIsComplete && ErrorHasLabel(InResult->Error, InLabel));
		TestTrue(FString::Printf(TEXT("%s: '%s' mentions '%s'"), InWhat, *InResult->Error, InContains), InResult->Error.Contains(InContains));
	};

	UCameraCalibration* EmptyCalibration = NewObject<UCameraCalibration>();

	ExpectRejected(UMetaHumanRobustFeatureMatcher::DiagnoseCalibration(nullptr, EmptyCalibration, { 0 }), TEXT("InvalidCaptureData"), TEXT("capture data asset is null"), TEXT("Null capture"));
	ExpectRejected(UMetaHumanRobustFeatureMatcher::DiagnoseCalibration(NewObject<UFootageCaptureData>(), EmptyCalibration, { 0 }), TEXT("InvalidCaptureData"), TEXT("but the capture has 0"), TEXT("Capture without cameras"));

	const FString TestDir = FPaths::ConvertRelativePathToFull(FPaths::AutomationTransientDir() / TEXT("DiagnoseCalibration") / TEXT("Rejects"));
	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*TestDir, false, true);
	};
	UFootageCaptureData* Capture = MakeGreyStereoCapture(TestDir, 3);
	if (!TestNotNull(TEXT("Grey stereo capture"), Capture) || !Capture)
	{
		return false;
	}

	UFootageCaptureData* NullSequenceCapture = NewObject<UFootageCaptureData>();
	NullSequenceCapture->ImageSequences = { Capture->ImageSequences[0], nullptr };
	ExpectRejected(UMetaHumanRobustFeatureMatcher::DiagnoseCalibration(NullSequenceCapture, EmptyCalibration, { 0 }), TEXT("InvalidCaptureData"), TEXT("Image sequence 1 of capture"), TEXT("Null second sequence"));

	UFootageCaptureData* SameCameraCapture = NewObject<UFootageCaptureData>();
	SameCameraCapture->ImageSequences = { Capture->ImageSequences[0], Capture->ImageSequences[0] };
	ExpectRejected(UMetaHumanRobustFeatureMatcher::DiagnoseCalibration(SameCameraCapture, EmptyCalibration, { 0 }), TEXT("InvalidCaptureData"), TEXT("Both image sequences of capture"), TEXT("Same camera twice"));

	// Init itself refuses it too: the native matcher would get one image for two cameras.
	UMetaHumanCalibrationDiagnosticsOptions* SameCameraOptions = NewObject<UMetaHumanCalibrationDiagnosticsOptions>();
	SameCameraOptions->CameraCalibration = EmptyCalibration;
	AddExpectedError(TEXT("Both image sequences have the camera ID"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Init fails when both sequences have the same camera ID"), NewObject<UMetaHumanRobustFeatureMatcher>()->Init(SameCameraCapture, SameCameraOptions));

	ExpectRejected(UMetaHumanRobustFeatureMatcher::DiagnoseCalibration(Capture, nullptr, { 0 }), TEXT("InvalidCalibration"), TEXT("camera calibration asset is null"), TEXT("Null calibration"));

	FMetaHumanCalibrationDiagnosticsParams ZeroThreshold;
	ZeroThreshold.FeatureMatchErrorThreshold = 0.0;
	ExpectRejected(UMetaHumanRobustFeatureMatcher::DiagnoseCalibration(Capture, EmptyCalibration, { 0 }, ZeroThreshold), TEXT("InvalidOptions"), TEXT("FeatureMatchErrorThreshold"), TEXT("Zero match threshold"));

	FMetaHumanCalibrationDiagnosticsParams InvertedArea;
	InvertedArea.AreaOfInterestCameraB.TopLeft = FVector2D(30.0, 20.0);
	InvertedArea.AreaOfInterestCameraB.BottomRight = FVector2D(10.0, 40.0);
	AddExpectedError(TEXT("Area of interest 1 is inverted"), EAutomationExpectedErrorFlags::Contains, 1);
	ExpectRejected(UMetaHumanRobustFeatureMatcher::DiagnoseCalibration(Capture, EmptyCalibration, { 0 }, InvertedArea), TEXT("InvalidOptions"), TEXT("AreaOfInterestCameraA/B"), TEXT("Inverted area"));

	FMetaHumanCalibrationDiagnosticsParams NaNArea;
	NaNArea.AreaOfInterestCameraA.TopLeft = FVector2D(10.0, 10.0);
	NaNArea.AreaOfInterestCameraA.BottomRight = FVector2D(std::numeric_limits<double>::quiet_NaN(), 40.0);
	AddExpectedError(TEXT("Area of interest 0 has a non-finite coordinate"), EAutomationExpectedErrorFlags::Contains, 1);
	ExpectRejected(UMetaHumanRobustFeatureMatcher::DiagnoseCalibration(Capture, EmptyCalibration, { 0 }, NaNArea), TEXT("InvalidOptions"), TEXT("finite coordinates"), TEXT("NaN area"));

	ExpectRejected(UMetaHumanRobustFeatureMatcher::DiagnoseCalibration(Capture, EmptyCalibration, {}), TEXT("InvalidOptions"), TEXT("FrameIndices is empty"), TEXT("No frames"));
	ExpectRejected(UMetaHumanRobustFeatureMatcher::DiagnoseCalibration(Capture, EmptyCalibration, { 1, 3 }), TEXT("InvalidOptions"),
		TEXT("FrameIndices contains frame index 3, but the two cameras share 3 frames"), TEXT("Frame out of range"));

	// A calibration with no cameras can't be matched to the capture's.
	AddExpectedError(TEXT("Could not determine calibration for the camera"), EAutomationExpectedErrorFlags::Contains, 1);
	ExpectRejected(UMetaHumanRobustFeatureMatcher::DiagnoseCalibration(Capture, EmptyCalibration, { 0 }), TEXT("InvalidCalibration"),
		TEXT("needs a calibration for each of the two cameras"), TEXT("Calibration without cameras"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDiagnoseCalibration_Result,
	"MetaHuman.Calibration.Diagnostics.DiagnoseCalibration.Result",
	UE::MetaHuman::Private::DiagnoseCalibrationTestUtils::TestFlags)

bool FDiagnoseCalibration_Result::RunTest(const FString& InParameters)
{
	using namespace UE::MetaHuman::Private::DiagnoseCalibrationTestUtils;
	using namespace UE::MetaHuman::CalibrationDiagnostics;

	// 800 x 800 images on the 8 x 8 grid: 100 px cells. Frame 3 has errors 1, 2, 3, 4 px in camera A (cells 0 to 3 of
	// row 0) and 2 px in camera B (cells 8 to 11 of row 1); frame 5 has 0.5 px everywhere; frame 4's images could not be read.
	const TArray<FString> Cameras = { TEXT("A"), TEXT("B") };
	FMetaHumanCalibrationErrorCalculator Calculator(FVector2D(DiagnosticsGridSize), Cameras, { FIntVector2(800, 800), FIntVector2(800, 800) });
	Calculator.Update(MakeFeatures(3, { 1.0, 2.0, 3.0, 4.0 }, { 2.0, 2.0, 2.0, 2.0 }));
	Calculator.Update(MakeFeatures(5, { 0.5, 0.5, 0.5, 0.5 }, { 0.5, 0.5, 0.5, 0.5 }));

	const TArray<FFrameStatus> FrameStatuses =
		{ { 3, EMetaHumanCalibrationFrameStatus::FeaturesFound }, { 4, EMetaHumanCalibrationFrameStatus::ImageUnreadable }, { 5, EMetaHumanCalibrationFrameStatus::FeaturesFound } };
	const FMetaHumanDiagnoseCalibrationResult Result = MakeDiagnoseCalibrationResult(Calculator, FrameStatuses, DiagnosticsGridSize, true);

	auto TestStatistics = [this](const TCHAR* InWhat, const FMetaHumanCalibrationErrorStatistics& InActual, double InRMS, double InMean, double InMedian, double InP90, int32 InCount)
	{
		TestEqual(FString::Printf(TEXT("%s RMS"), InWhat), InActual.RMS, InRMS, 1e-6);
		TestEqual(FString::Printf(TEXT("%s mean"), InWhat), InActual.Mean, InMean, 1e-6);
		TestEqual(FString::Printf(TEXT("%s median"), InWhat), InActual.Median, InMedian, 1e-6);
		TestEqual(FString::Printf(TEXT("%s P90"), InWhat), InActual.P90, InP90, 1e-6);
		TestEqual(FString::Printf(TEXT("%s point count"), InWhat), InActual.PointCount, InCount);
	};

	TestTrue(TEXT("Grid is 8 x 8"), Result.GridSize == FIntPoint(8, 8));
	TestEqual(TEXT("Two frames have features"), Result.FramesWithFeatures, 2);
	if (!TestEqual(TEXT("One entry per requested frame"), Result.Frames.Num(), 3))
	{
		return false;
	}

	const FMetaHumanCalibrationFrameDiagnostics& Frame3 = Result.Frames[0];
	TestTrue(TEXT("Frame 3 found features"), Frame3.FrameIndex == 3 && Frame3.Status == EMetaHumanCalibrationFrameStatus::FeaturesFound);
	TestStatistics(TEXT("Frame 3, both cameras"), Frame3.Errors, FMath::Sqrt(5.75), 2.25, 2.0, 3.0, 8);
	TestStatistics(TEXT("Frame 3, camera A"), Frame3.CameraA.Errors, FMath::Sqrt(7.5), 2.5, 2.5, 3.0, 4);
	TestStatistics(TEXT("Frame 3, camera B"), Frame3.CameraB.Errors, 2.0, 2.0, 2.0, 2.0, 4);
	if (TestEqual(TEXT("Frame 3, camera A has a cell per grid position"), Frame3.CameraA.Cells.Num(), 64))
	{
		TestStatistics(TEXT("Frame 3, camera A cell 3"), Frame3.CameraA.Cells[3], 4.0, 4.0, 4.0, 4.0, 1);
		TestEqual(TEXT("Frame 3, camera A's second row is empty"), Frame3.CameraA.Cells[8].PointCount, 0);
	}
	if (TestEqual(TEXT("Frame 3, camera B has a cell per grid position"), Frame3.CameraB.Cells.Num(), 64))
	{
		TestStatistics(TEXT("Frame 3, camera B cell 8"), Frame3.CameraB.Cells[8], 2.0, 2.0, 2.0, 2.0, 1);
	}

	const FMetaHumanCalibrationFrameDiagnostics& Frame4 = Result.Frames[1];
	TestTrue(TEXT("Frame 4 keeps its status and carries nothing"), Frame4.FrameIndex == 4 && Frame4.Status == EMetaHumanCalibrationFrameStatus::ImageUnreadable
		&& Frame4.Errors.PointCount == 0 && Frame4.CameraA.Cells.IsEmpty() && Frame4.CameraB.Cells.IsEmpty());

	// Pooled over frames 3 and 5.
	TestStatistics(TEXT("All frames, both cameras"), Result.Errors, FMath::Sqrt(48.0 / 16.0), 1.375, 0.75, 2.0, 16);
	TestStatistics(TEXT("All frames, camera A"), Result.CameraA.Errors, FMath::Sqrt(31.0 / 8.0), 1.5, 0.75, 3.0, 8);
	if (TestEqual(TEXT("All frames, camera A has a cell per grid position"), Result.CameraA.Cells.Num(), 64))
	{
		TestStatistics(TEXT("All frames, camera A cell 0"), Result.CameraA.Cells[0], FMath::Sqrt(1.25 / 2.0), 0.75, 0.75, 0.5, 2);
	}

	// By default each frame leaves out its own cells; everything else is the same.
	const FMetaHumanDiagnoseCalibrationResult Compact = MakeDiagnoseCalibrationResult(Calculator, FrameStatuses, DiagnosticsGridSize, false);
	TestTrue(TEXT("Without frame cells, no frame has cells"), Compact.Frames.Num() == 3 && Algo::AllOf(Compact.Frames, [](const FMetaHumanCalibrationFrameDiagnostics& InFrame)
		{
			return InFrame.CameraA.Cells.IsEmpty() && InFrame.CameraB.Cells.IsEmpty();
		}));
	TestStatistics(TEXT("Without frame cells, frame 3 still has its errors"), Compact.Frames[0].CameraA.Errors, FMath::Sqrt(7.5), 2.5, 2.5, 3.0, 4);
	TestEqual(TEXT("Without frame cells, frame 3 still has its score"), Compact.Frames[0].CameraA.Scores.TotalScore, Frame3.CameraA.Scores.TotalScore);
	if (TestEqual(TEXT("Without frame cells, the pooled cells are still there"), Compact.CameraA.Cells.Num(), 64))
	{
		TestStatistics(TEXT("Without frame cells, pooled camera A cell 0"), Compact.CameraA.Cells[0], FMath::Sqrt(1.25 / 2.0), 0.75, 0.75, 0.5, 2);
	}
	TestEqual(TEXT("Without frame cells, the same Score"), Compact.Score, Result.Score);

	// The scores are FMetaHumanCalibrationErrorAnalysis's, and the overall Score is how the diagnostics-based selector ranks.
	const TMap<FString, FCameraCalibrationScore> Scores = FMetaHumanCalibrationErrorAnalysis(Calculator, { 3, 5 }).Analyze();
	TestEqual(TEXT("Frame 3, camera A error score"), Frame3.CameraA.Scores.ErrorScore, Scores[TEXT("A")].ErrorScorePerFrame[3].TotalErrorScore, 1e-9);
	TestEqual(TEXT("Frame 3, camera A coverage score"), Frame3.CameraA.Scores.CoverageScore, Scores[TEXT("A")].CoverageScorePerFrame[3], 1e-9);
	TestEqual(TEXT("Frame 3, camera B total score"), Frame3.CameraB.Scores.TotalScore, Scores[TEXT("B")].TotalScorePerFrame[3], 1e-9);
	TestEqual(TEXT("Camera A mean total score"), Result.CameraA.Scores.TotalScore, Scores[TEXT("A")].MeanTotalScore, 1e-9);
	TestEqual(TEXT("Camera B mean coverage score"), Result.CameraB.Scores.CoverageScore, Scores[TEXT("B")].MeanCoverageScore, 1e-9);
	TestEqual(TEXT("Score is the mean of the cameras' total scores"), Result.Score, (Scores[TEXT("A")].MeanTotalScore + Scores[TEXT("B")].MeanTotalScore) / 2.0, 1e-9);
	TestTrue(TEXT("Score is between 0 and 1"), Result.Score >= 0.0 && Result.Score <= 1.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDiagnoseCalibration_NoFeaturesError,
	"MetaHuman.Calibration.Diagnostics.DiagnoseCalibration.NoFeaturesError",
	UE::MetaHuman::Private::DiagnoseCalibrationTestUtils::TestFlags)

bool FDiagnoseCalibration_NoFeaturesError::RunTest(const FString& InParameters)
{
	using namespace UE::MetaHuman::CalibrationDiagnostics;
	using EStatus = EMetaHumanCalibrationFrameStatus;

	const TPair<const TCHAR*, FString> NoMatches = MakeNoFeaturesError({ { 1, EStatus::NoFeatures }, { 2, EStatus::NoFeatures } }, FString());
	TestEqual(TEXT("Frames without matches: label"), FString(NoMatches.Key), FString(ErrorLabel::NoFeaturesFound));
	TestTrue(TEXT("Frames without matches: counts the frames"), NoMatches.Value.Contains(TEXT("on any of the 2 frames.")));

	const TPair<const TCHAR*, FString> MatcherFailed = MakeNoFeaturesError({ { 1, EStatus::NoFeatures }, { 2, EStatus::MatcherFailed } }, FString());
	TestEqual(TEXT("A matcher failure: label"), FString(MatcherFailed.Key), FString(ErrorLabel::NoFeaturesFound));
	TestTrue(TEXT("A matcher failure is counted"), MatcherFailed.Value.Contains(TEXT("the feature matcher failed on 1 of them")));

	const TPair<const TCHAR*, FString> Unreadable = MakeNoFeaturesError(
		{ { 1, EStatus::NoFeatures }, { 2, EStatus::ImageUnreadable }, { 3, EStatus::MatcherFailed } }, TEXT("D:/Footage/frame_0002.png"));
	TestEqual(TEXT("An unreadable image makes it a capture problem"), FString(Unreadable.Key), FString(ErrorLabel::InvalidCaptureData));
	TestTrue(TEXT("The unreadable images are counted"), Unreadable.Value.Contains(TEXT("the images of 1 of the 3 frames could not be read")));
	TestTrue(TEXT("An unreadable image is named"), Unreadable.Value.Contains(TEXT("'D:/Footage/frame_0002.png'")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDiagnoseCalibration_ApiContract,
	"MetaHuman.Calibration.Diagnostics.DiagnoseCalibration.ApiContract",
	UE::MetaHuman::Private::DiagnoseCalibrationTestUtils::TestFlags)

bool FDiagnoseCalibration_ApiContract::RunTest(const FString& InParameters)
{
	const UClass* MatcherClass = UMetaHumanRobustFeatureMatcher::StaticClass();
	TestTrue(TEXT("The matcher is a toolset provider, so AI Assistant sees DiagnoseCalibration"), MatcherClass->ImplementsInterface(UToolsetProvider::StaticClass()));

	const UFunction* Function = MatcherClass->FindFunctionByName(TEXT("DiagnoseCalibration"));
	if (TestNotNull(TEXT("DiagnoseCalibration exists"), Function) && Function)
	{
		TestTrue(TEXT("DiagnoseCalibration is static"), Function->HasAnyFunctionFlags(FUNC_Static));
		TestFalse(TEXT("DiagnoseCalibration is not BlueprintCallable"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
#if WITH_EDITORONLY_DATA
		TestTrue(TEXT("DiagnoseCalibration is PythonCallable"), Function->HasMetaData(TEXT("PythonCallable")));
		TestTrue(TEXT("DiagnoseCalibration is AICallable"), Function->HasMetaData(TEXT("AICallable")));
#endif
	}

	TestTrue(TEXT("The result derives from UCaptureCancellableAsyncResult"),
		UMetaHumanDiagnoseCalibrationAsyncResult::StaticClass()->IsChildOf(UCaptureCancellableAsyncResult::StaticClass()));

	for (const TCHAR* FunctionName : { TEXT("Init"), TEXT("DetectFeatures"), TEXT("GetFeatures"), TEXT("GetImagePaths"), TEXT("GetCameraNames"), TEXT("GetImageSizes") })
	{
		const UFunction* Existing = MatcherClass->FindFunctionByName(FunctionName);
		TestTrue(FString::Printf(TEXT("%s is still BlueprintCallable"), FunctionName), Existing && Existing->HasAnyFunctionFlags(FUNC_BlueprintCallable));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
