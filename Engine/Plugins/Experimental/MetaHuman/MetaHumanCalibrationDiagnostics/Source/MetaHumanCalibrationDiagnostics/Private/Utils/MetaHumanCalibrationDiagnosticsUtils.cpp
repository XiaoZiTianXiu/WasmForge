// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Utils/MetaHumanCalibrationDiagnosticsUtils.h"

#include "Utils/MetaHumanCalibrationErrorAnalysis.h"
#include "Utils/MetaHumanCalibrationErrorCalculator.h"

#include "Algo/AllOf.h"

DEFINE_LOG_CATEGORY_STATIC(LogMetaHumanCalibrationDiagnosticsUtils, Log, All);

namespace UE::MetaHuman::CalibrationDiagnostics
{

TOptional<TArray<TOptional<FBox2D>>> GetAreasOfInterest(const TArray<FMetaHumanAreaOfInterest>& InAreas)
{
	static constexpr int32 NumberOfCameras = 2;
	if (InAreas.Num() > NumberOfCameras)
	{
		UE_LOGF(LogMetaHumanCalibrationDiagnosticsUtils, Error, "Found %d areas of interest; pass at most one per camera (%d).", InAreas.Num(), NumberOfCameras);
		return {};
	}

	TArray<TOptional<FBox2D>> Areas;
	for (int32 Index = 0; Index < InAreas.Num(); ++Index)
	{
		const FMetaHumanAreaOfInterest& Area = InAreas[Index];
		if (!FMath::IsFinite(Area.TopLeft.X) || !FMath::IsFinite(Area.TopLeft.Y) || !FMath::IsFinite(Area.BottomRight.X) || !FMath::IsFinite(Area.BottomRight.Y))
		{
			UE_LOGF(LogMetaHumanCalibrationDiagnosticsUtils, Error, "Area of interest %d has a non-finite coordinate: TopLeft (%ls), BottomRight (%ls).",
				Index, *Area.TopLeft.ToString(), *Area.BottomRight.ToString());
			return {};
		}

		if (Area.TopLeft == Area.BottomRight)
		{
			Areas.Add({});
			continue;
		}

		if (Area.BottomRight.X <= Area.TopLeft.X || Area.BottomRight.Y <= Area.TopLeft.Y)
		{
			UE_LOGF(LogMetaHumanCalibrationDiagnosticsUtils, Error, "Area of interest %d is inverted: BottomRight (%ls) must be right of and below TopLeft (%ls).",
				Index, *Area.BottomRight.ToString(), *Area.TopLeft.ToString());
			return {};
		}

		Areas.Add(Area.GetBox2D());
	}

	return Areas;
}

void KeepPointsInAreasOfInterest(const TArray<TOptional<FBox2D>>& InAreas, FDetectedFeatures& InOutFeatures)
{
	const int32 NumberOfPoints = InOutFeatures.Points3d.Num();
	const int32 NumberOfCameras = InOutFeatures.CameraPoints.Num();

	const bool bParallel = InOutFeatures.Points3dReprojected.Num() == NumberOfCameras
		&& Algo::AllOf(InOutFeatures.CameraPoints, [NumberOfPoints](const FCameraPoints& InPoints) { return InPoints.Points.Num() == NumberOfPoints; })
		&& Algo::AllOf(InOutFeatures.Points3dReprojected, [NumberOfPoints](const FCameraPoints& InPoints) { return InPoints.Points.Num() == NumberOfPoints; });

	if (!ensureMsgf(bParallel, TEXT("Detected features are not one entry per point; the areas of interest are not applied.")))
	{
		return;
	}

	TBitArray<> Keep(true, NumberOfPoints);
	for (int32 CameraIndex = 0; CameraIndex < FMath::Min(InAreas.Num(), NumberOfCameras); ++CameraIndex)
	{
		if (!InAreas[CameraIndex].IsSet())
		{
			continue;
		}

		const FBox2D& Area = InAreas[CameraIndex].GetValue();
		const TArray<FVector2D>& Points = InOutFeatures.CameraPoints[CameraIndex].Points;
		for (int32 PointIndex = 0; PointIndex < NumberOfPoints; ++PointIndex)
		{
			if (!Area.IsInside(Points[PointIndex]))
			{
				Keep[PointIndex] = false;
			}
		}
	}

	auto Filter = [&Keep](auto& InOutArray)
	{
		std::remove_reference_t<decltype(InOutArray)> Kept;
		Kept.Reserve(InOutArray.Num());
		for (int32 PointIndex = 0; PointIndex < InOutArray.Num(); ++PointIndex)
		{
			if (Keep[PointIndex])
			{
				Kept.Add(InOutArray[PointIndex]);
			}
		}
		InOutArray = MoveTemp(Kept);
	};

	Filter(InOutFeatures.Points3d);
	for (int32 CameraIndex = 0; CameraIndex < NumberOfCameras; ++CameraIndex)
	{
		Filter(InOutFeatures.CameraPoints[CameraIndex].Points);
		Filter(InOutFeatures.Points3dReprojected[CameraIndex].Points);
	}
}


namespace Private
{

static FMetaHumanCalibrationErrorStatistics ToStatistics(const FMetaHumanCalibrationErrorCalculator::FErrors& InErrors)
{
	FMetaHumanCalibrationErrorStatistics Statistics;
	Statistics.PointCount = InErrors.Errors.Num();
	if (Statistics.PointCount > 0)
	{
		Statistics.RMS = InErrors.RMSError;
		Statistics.Mean = InErrors.MeanError;
		Statistics.Median = InErrors.MedianError;
		Statistics.P90 = InErrors.P90Error;
	}
	return Statistics;
}

static FMetaHumanCalibrationErrorStatistics ToStatistics(const TArray<double>& InErrors)
{
	return InErrors.IsEmpty() ? FMetaHumanCalibrationErrorStatistics() : ToStatistics(FMetaHumanCalibrationErrorCalculator::CalculateErrors(InErrors));
}

}

TPair<const TCHAR*, FString> MakeNoFeaturesError(const TArray<FFrameStatus>& InFrameStatuses, const FString& InUnreadableImagePath)
{
	int32 NoFeatures = 0;
	int32 ImageUnreadable = 0;
	int32 MatcherFailed = 0;
	for (const FFrameStatus& FrameStatus : InFrameStatuses)
	{
		switch (FrameStatus.Value)
		{
			case EMetaHumanCalibrationFrameStatus::NoFeatures: ++NoFeatures; break;
			case EMetaHumanCalibrationFrameStatus::ImageUnreadable: ++ImageUnreadable; break;
			case EMetaHumanCalibrationFrameStatus::MatcherFailed: ++MatcherFailed; break;
			default: break;
		}
	}

	if (ImageUnreadable > 0)
	{
		return { ErrorLabel::InvalidCaptureData, FString::Printf(
			TEXT("No frame had features: the images of %d of the %d frames could not be read, for example '%s'. The footage files are missing, unreadable or corrupt; re-ingest or repair the capture."),
			ImageUnreadable, InFrameStatuses.Num(), *InUnreadableImagePath) };
	}

	FString Message = FString::Printf(TEXT("No features could be matched between the cameras on any of the %d frames"), InFrameStatuses.Num());
	if (MatcherFailed > 0)
	{
		Message += FString::Printf(TEXT(" (the feature matcher failed on %d of them; the log has the reason)"), MatcherFailed);
	}
	Message += TEXT(". Try frames where both cameras see the subject clearly, or check that the calibration belongs to this capture.");
	return { ErrorLabel::NoFeaturesFound, MoveTemp(Message) };
}

FMetaHumanDiagnoseCalibrationResult MakeDiagnoseCalibrationResult(const FMetaHumanCalibrationErrorCalculator& InCalculator,
																  const TArray<FFrameStatus>& InFrameStatuses,
																  const FIntPoint& InGridSize,
																  bool bInIncludeFrameCells)
{
	using FErrors = FMetaHumanCalibrationErrorCalculator::FErrors;

	TArray<int32> FramesWithFeatures;
	for (const FFrameStatus& FrameStatus : InFrameStatuses)
	{
		if (FrameStatus.Value == EMetaHumanCalibrationFrameStatus::FeaturesFound)
		{
			FramesWithFeatures.Add(FrameStatus.Key);
		}
	}
	check(!FramesWithFeatures.IsEmpty());

	const TArray<FString> CameraNames = InCalculator.GetCameraNames();
	check(CameraNames.Num() == 2);

	const TMap<FString, FCameraCalibrationScore> Scores = FMetaHumanCalibrationErrorAnalysis(InCalculator, FramesWithFeatures).Analyze();
	const int32 NumberOfCells = InCalculator.GetBlockNum();

	FMetaHumanDiagnoseCalibrationResult Result;
	Result.GridSize = InGridSize;
	Result.FramesWithFeatures = FramesWithFeatures.Num();

	// Every frame's errors, kept to pool them across frames: both cameras, per camera, and per camera per cell.
	TArray<double> AllErrors;
	TArray<double> CameraErrors[2];
	TArray<TArray<double>> CellErrors[2];
	CellErrors[0].SetNum(NumberOfCells);
	CellErrors[1].SetNum(NumberOfCells);

	for (const FFrameStatus& FrameStatus : InFrameStatuses)
	{
		const int32 Frame = FrameStatus.Key;
		FMetaHumanCalibrationFrameDiagnostics& FrameDiagnostics = Result.Frames.AddDefaulted_GetRef();
		FrameDiagnostics.FrameIndex = Frame;
		FrameDiagnostics.Status = FrameStatus.Value;
		if (FrameDiagnostics.Status != EMetaHumanCalibrationFrameStatus::FeaturesFound)
		{
			continue;
		}

		FrameDiagnostics.Errors = Private::ToStatistics(InCalculator.GetErrorsForFrame(Frame));

		for (int32 CameraIndex = 0; CameraIndex < 2; ++CameraIndex)
		{
			const FString& CameraName = CameraNames[CameraIndex];
			FMetaHumanCalibrationCameraDiagnostics& Camera = CameraIndex == 0 ? FrameDiagnostics.CameraA : FrameDiagnostics.CameraB;

			const FErrors CameraFrameErrors = InCalculator.GetErrorsForFrame(CameraName, Frame);
			Camera.Errors = Private::ToStatistics(CameraFrameErrors);
			CameraErrors[CameraIndex].Append(CameraFrameErrors.Errors);
			AllErrors.Append(CameraFrameErrors.Errors);

			if (bInIncludeFrameCells)
			{
				Camera.Cells.Reserve(NumberOfCells);
			}
			for (int32 Cell = 0; Cell < NumberOfCells; ++Cell)
			{
				const FErrors CellFrameErrors = InCalculator.GetErrorsForBlock(CameraName, Cell, Frame);
				if (bInIncludeFrameCells)
				{
					Camera.Cells.Add(Private::ToStatistics(CellFrameErrors));
				}
				CellErrors[CameraIndex][Cell].Append(CellFrameErrors.Errors);
			}

			const FCameraCalibrationScore& CameraScore = Scores[CameraName];
			Camera.Scores.ErrorScore = CameraScore.ErrorScorePerFrame[Frame].TotalErrorScore;
			Camera.Scores.CoverageScore = CameraScore.CoverageScorePerFrame[Frame];
			Camera.Scores.TotalScore = CameraScore.TotalScorePerFrame[Frame];
		}
	}

	Result.Errors = Private::ToStatistics(AllErrors);

	for (int32 CameraIndex = 0; CameraIndex < 2; ++CameraIndex)
	{
		FMetaHumanCalibrationCameraDiagnostics& Camera = CameraIndex == 0 ? Result.CameraA : Result.CameraB;
		Camera.Errors = Private::ToStatistics(CameraErrors[CameraIndex]);

		Camera.Cells.Reserve(NumberOfCells);
		for (const TArray<double>& Errors : CellErrors[CameraIndex])
		{
			Camera.Cells.Add(Private::ToStatistics(Errors));
		}

		const FCameraCalibrationScore& CameraScore = Scores[CameraNames[CameraIndex]];
		Camera.Scores.ErrorScore = CameraScore.MeanErrorScore;
		Camera.Scores.CoverageScore = CameraScore.MeanCoverageScore;
		Camera.Scores.TotalScore = CameraScore.MeanTotalScore;
	}

	// As UMetaHumanDiagnosticsBasedSelector ranks calibrations.
	Result.Score = (Result.CameraA.Scores.TotalScore + Result.CameraB.Scores.TotalScore) / 2.0;

	return Result;
}

}