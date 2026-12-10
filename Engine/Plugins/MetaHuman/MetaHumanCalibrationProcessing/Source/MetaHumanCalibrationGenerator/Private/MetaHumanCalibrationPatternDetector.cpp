// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCalibrationPatternDetector.h"

#include "Async/ParallelFor.h"
#include "Async/Monitor.h"
#include "Async/TaskProgress.h"

#include "Misc/FileHelper.h"

#include "Utils/MetaHumanCalibrationUtils.h"

namespace UE::MetaHuman::Private
{

TOptional<double> CalculateMedianSquarePitch(
	const TArray<FVector2D>& InCornerPoints,
	int32 InPatternWidth,
	int32 InPatternHeight)
{
	if (InPatternWidth < 2 || InPatternHeight < 2 ||
		InCornerPoints.Num() != InPatternWidth * InPatternHeight)
	{
		return {};
	}

	TArray<double> Pitches;
	Pitches.Reserve((InPatternWidth - 1) * InPatternHeight + InPatternWidth * (InPatternHeight - 1));

	for (int32 Row = 0; Row < InPatternHeight; ++Row)
	{
		for (int32 Column = 0; Column < InPatternWidth; ++Column)
		{
			const int32 PointIndex = Row * InPatternWidth + Column;

			if (Column + 1 < InPatternWidth)
			{
				Pitches.Add(FVector2D::Distance(InCornerPoints[PointIndex], InCornerPoints[PointIndex + 1]));
			}

			if (Row + 1 < InPatternHeight)
			{
				Pitches.Add(FVector2D::Distance(InCornerPoints[PointIndex], InCornerPoints[PointIndex + InPatternWidth]));
			}
		}
	}

	Pitches.Sort();
	if (Pitches.IsEmpty())
	{
		return {};
	}

	const int32 MiddleIndex = Pitches.Num() / 2;
	const double MedianPitch = Pitches.Num() % 2 == 0
		? (Pitches[MiddleIndex - 1] + Pitches[MiddleIndex]) * 0.5
		: Pitches[MiddleIndex];

	return MedianPitch > UE_DOUBLE_SMALL_NUMBER ? TOptional<double>(MedianPitch) : TOptional<double>();
}

}

TUniquePtr<FMetaHumanCalibrationPatternDetector> 
FMetaHumanCalibrationPatternDetector::CreateFromExistingCalibrator(
	TSharedPtr<UE::Wrappers::FMetaHumanStereoCalibrator> InStereoCalibrator,
	const FPatternInfo& InPatternInfo)
{
	return MakeUnique<FMetaHumanCalibrationPatternDetector>(FPrivateToken(), MoveTemp(InStereoCalibrator), InPatternInfo);
}

TUniquePtr<FMetaHumanCalibrationPatternDetector> 
FMetaHumanCalibrationPatternDetector::CreateFromNew(const FPatternInfo& InBoardInfo, 
													const TArray<FCameraInfo>& InCameras,
													float InScale)
{
	TSharedPtr<UE::Wrappers::FMetaHumanStereoCalibrator> StereoCalibrator = 
		MakeShared<UE::Wrappers::FMetaHumanStereoCalibrator>();

	bool bResult = StereoCalibrator->Init(InBoardInfo.Width, InBoardInfo.Height, InBoardInfo.SquareSize);
	if (!bResult)
	{
		return nullptr;
	}

	for (const FCameraInfo& Camera : InCameras)
	{
		bResult &= StereoCalibrator->AddCamera(Camera.Name, Camera.Dimensions.X * InScale, Camera.Dimensions.Y * InScale);
	}

	if (!bResult)
	{
		return nullptr;
	}

	return MakeUnique<FMetaHumanCalibrationPatternDetector>(FPrivateToken(), MoveTemp(StereoCalibrator), InBoardInfo, InScale);
}

FMetaHumanCalibrationPatternDetector::FMetaHumanCalibrationPatternDetector(
	FPrivateToken,
	TSharedPtr<UE::Wrappers::FMetaHumanStereoCalibrator> InStereoCalibrator,
	const FPatternInfo& InPatternInfo,
	TOptional<float> InScale)
	: StereoCalibrator(MoveTemp(InStereoCalibrator))
	, Scale(MoveTemp(InScale))
	, PatternWidth(InPatternInfo.Width)
	, PatternHeight(InPatternInfo.Height)
{
}

void FMetaHumanCalibrationPatternDetector::SetOnProgressReporter(FProgressReporter InProgressReporter)
{
	ProgressReporter = MoveTemp(InProgressReporter);
}

void FMetaHumanCalibrationPatternDetector::SetMaximumNumberOfThreads(int32 InMaximumNumberOfThreads)
{
	if (!GThreadPool)
	{
		return;
	}

	if (InMaximumNumberOfThreads > 0 && InMaximumNumberOfThreads < GThreadPool->GetNumThreads())
	{
		MaximumNumberOfThreads = InMaximumNumberOfThreads;
	}
}

void FMetaHumanCalibrationPatternDetector::SetStopToken(UE::CaptureManager::FStopToken InStopToken)
{
	StopToken = MoveTemp(InStopToken);
}

FMetaHumanCalibrationPatternDetector::FDetectedFrames 
FMetaHumanCalibrationPatternDetector::DetectPatterns(const TPair<FString, FString>& InCameraNames,
													 const TPair<TArray<FString>, TArray<FString>>& InFilteredFrames,
													 const FSharpnessCriterion& InSharpnessCriterion,
													 FOnFailureFrameProvider InOnFailureFrameProvider)
{
	using namespace UE::CaptureManager;
	using namespace UE::Wrappers;

	TMonitor<FDetectedFrames> ValidFrames;

	const FString& FirstCameraName = InCameraNames.Key;
	const FString& SecondCameraName = InCameraNames.Value;

	if (InFilteredFrames.Key.IsEmpty() || InFilteredFrames.Value.IsEmpty())
	{
		return FDetectedFrames();
	}

	if (InFilteredFrames.Key.Num() != InFilteredFrames.Value.Num())
	{
		return FDetectedFrames();
	}

	const int32 TotalNumberOfImages = InFilteredFrames.Key.Num();

	int32 NumberOfThreadsActuallyUsed = MaximumNumberOfThreads > TotalNumberOfImages ? TotalNumberOfImages : MaximumNumberOfThreads;

	const int32 NumberOfImagesPerThread = InFilteredFrames.Key.Num() / NumberOfThreadsActuallyUsed;

	TSharedPtr<FTaskProgress> TaskProgress;
	if (ProgressReporter.IsBound())
	{
		TaskProgress = 
			MakeShared<FTaskProgress>(NumberOfThreadsActuallyUsed, FTaskProgress::FProgressReporter::CreateLambda([this](double InProgress)
			{
				ProgressReporter.Execute(InProgress);
			}));
	}

	ParallelFor(NumberOfThreadsActuallyUsed, [&](int32 InChunkIndex)
	{
		FTaskProgress::FTask Task = TaskProgress ? TaskProgress->StartTask() : FTaskProgress::FTask();
		int32 StartIndex = InChunkIndex * NumberOfImagesPerThread;

		if (StartIndex > TotalNumberOfImages)
		{
			return;
		}

		int32 NumberOfFrames = (StartIndex + NumberOfImagesPerThread) <= TotalNumberOfImages ?
			NumberOfImagesPerThread : FMath::Min(TotalNumberOfImages - NumberOfImagesPerThread, 0);

		const int32 Left = TotalNumberOfImages - (StartIndex + NumberOfImagesPerThread);
		if (Left < NumberOfImagesPerThread)
		{
			NumberOfFrames += Left;
		}

		for (int32 Index = StartIndex; Index < StartIndex + NumberOfFrames; ++Index)
		{
			if (StopToken.IsSet() && StopToken->IsStopRequested())
			{
				// Interrupt early
				return;
			}

			FFramePaths CurrentFrame = { InFilteredFrames.Key[Index], InFilteredFrames.Value[Index] };
			TOptional<FDetectedFrame> DetectedFrame =
				DetectPattern({ FirstCameraName, SecondCameraName }, CurrentFrame, InSharpnessCriterion);

			if (!DetectedFrame.IsSet() && InOnFailureFrameProvider.IsBound())
			{
				for (int32 Try = 1; Try <= 5; ++Try)
				{
					if (StopToken.IsSet() && StopToken->IsStopRequested())
					{
						// Interrupt early
						return;
					}

					TOptional<FFramePaths> NewFrame = InOnFailureFrameProvider.Execute(CurrentFrame, Try);

					if (!NewFrame.IsSet())
					{
						break;
					}

					DetectedFrame =
						DetectPattern({ FirstCameraName, SecondCameraName }, NewFrame.GetValue(), InSharpnessCriterion);

					if (DetectedFrame.IsSet())
					{
						break;
					}
				}
			}

			Task.Update(1.0 / (StartIndex + NumberOfFrames));

			if (DetectedFrame.IsSet())
			{
				TMonitor<FDetectedFrames>::FHelper Helper = ValidFrames.Lock();
				Helper->Emplace(Index, MoveTemp(DetectedFrame.GetValue()));
			}
		}
	});

	return ValidFrames.Claim();
}

TOptional<FMetaHumanCalibrationPatternDetector::FDetectedFrame> 
FMetaHumanCalibrationPatternDetector::DetectPattern(const TPair<FString, FString>& InCameraNames,
													const TPair<FString, FString>& InFramePath,
													const FSharpnessCriterion& InSharpnessCriterion)
{
	FFrameDiagnosis Diagnosis = DiagnosePattern(InCameraNames, InFramePath, InSharpnessCriterion);
	if (Diagnosis.Outcome != EOutcome::Detected)
	{
		return {};
	}

	FDetectedFrame ValidFrame;
	ValidFrame.Emplace(InCameraNames.Key, MoveTemp(Diagnosis.First.Corners));
	ValidFrame.Emplace(InCameraNames.Value, MoveTemp(Diagnosis.Second.Corners));

	return ValidFrame;
}

FMetaHumanCalibrationPatternDetector::FFrameDiagnosis
FMetaHumanCalibrationPatternDetector::DiagnosePattern(const TPair<FString, FString>& InCameraNames,
													  const TPair<FString, FString>& InFramePath,
													  const FSharpnessCriterion& InSharpnessCriterion)
{
	using namespace UE::Wrappers;
	using namespace UE::MetaHuman;

	FFrameDiagnosis Diagnosis;

	TOptional<FImage> FirstCameraImageOpt = Image::GetGrayscaleImage(InFramePath.Key);
	if (!FirstCameraImageOpt.IsSet())
	{
		// The second image is not decoded, so its readability is left unknown (true).
		Diagnosis.First.bImageReadable = false;
		Diagnosis.Outcome = EOutcome::ImageUnreadable;
		return Diagnosis;
	}

	TOptional<FImage> SecondCameraImageOpt = Image::GetGrayscaleImage(InFramePath.Value);
	if (!SecondCameraImageOpt.IsSet())
	{
		Diagnosis.Second.bImageReadable = false;
		Diagnosis.Outcome = EOutcome::ImageUnreadable;
		return Diagnosis;
	}

	FImage FirstCameraImage = MoveTemp(FirstCameraImageOpt.GetValue());
	FImage SecondCameraImage = MoveTemp(SecondCameraImageOpt.GetValue());

	if (Scale.IsSet())
	{
		float ScaleValue = Scale.GetValue();

		FImageCore::ResizeImageInPlace(FirstCameraImage, FirstCameraImage.SizeX * ScaleValue, FirstCameraImage.SizeY * ScaleValue);
		FImageCore::ResizeImageInPlace(SecondCameraImage, SecondCameraImage.SizeX * ScaleValue, SecondCameraImage.SizeY * ScaleValue);
	}

	double FirstCameraImageChessboardSharpness = 0.0;
	Diagnosis.First.bFound = StereoCalibrator->DetectPattern(InCameraNames.Key, FirstCameraImage.RawData.GetData(), Diagnosis.First.Corners, FirstCameraImageChessboardSharpness);

	double SecondCameraImageChessboardSharpness = 0.0;
	Diagnosis.Second.bFound = StereoCalibrator->DetectPattern(InCameraNames.Value, SecondCameraImage.RawData.GetData(), Diagnosis.Second.Corners, SecondCameraImageChessboardSharpness);

	// Both measured in the detection image's pixels, so the ratio depends on the scale only slightly: downscaling
	// blurs the edges a little, and an edge can't measure narrower than about a pixel.
	auto MeasureEdgeBlur = [this](FCameraDiagnosis& InOutCamera, double InSharpness)
	{
		if (!InOutCamera.bFound)
		{
			InOutCamera.Corners.Reset();
			return;
		}

		const TOptional<double> SquarePitch = Private::CalculateMedianSquarePitch(InOutCamera.Corners, PatternWidth, PatternHeight);
		if (SquarePitch.IsSet())
		{
			InOutCamera.EdgeBlurRatio = InSharpness / SquarePitch.GetValue();
		}
	};

	MeasureEdgeBlur(Diagnosis.First, FirstCameraImageChessboardSharpness);
	MeasureEdgeBlur(Diagnosis.Second, SecondCameraImageChessboardSharpness);

	bool bSharpEnough = false;

	if (Diagnosis.First.bFound && Diagnosis.Second.bFound)
	{
		if (InSharpnessCriterion.LegacyAbsolutePixelThreshold.IsSet())
		{
			const float LegacyThreshold = Scale.IsSet() ?
				InSharpnessCriterion.LegacyAbsolutePixelThreshold.GetValue() * Scale.GetValue() : InSharpnessCriterion.LegacyAbsolutePixelThreshold.GetValue();

			bSharpEnough = FirstCameraImageChessboardSharpness < LegacyThreshold && SecondCameraImageChessboardSharpness < LegacyThreshold;
		}
		else
		{
			bSharpEnough = Diagnosis.First.EdgeBlurRatio.IsSet() && Diagnosis.Second.EdgeBlurRatio.IsSet()
				&& Diagnosis.First.EdgeBlurRatio.GetValue() <= InSharpnessCriterion.MaximumEdgeBlurRatio
				&& Diagnosis.Second.EdgeBlurRatio.GetValue() <= InSharpnessCriterion.MaximumEdgeBlurRatio;
		}
	}

	if (Scale.IsSet())
	{
		Points::ScalePointsInPlace(Diagnosis.First.Corners, Scale.GetValue());
		Points::ScalePointsInPlace(Diagnosis.Second.Corners, Scale.GetValue());
	}

	if (!Diagnosis.First.bFound || !Diagnosis.Second.bFound)
	{
		Diagnosis.Outcome = EOutcome::NotFound;
	}
	else
	{
		Diagnosis.Outcome = bSharpEnough ? EOutcome::Detected : EOutcome::TooBlurry;
	}

	return Diagnosis;
}
