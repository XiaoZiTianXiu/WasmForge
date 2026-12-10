// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineProgressSmoothing.h"
#include "Math/UnrealMathUtility.h"

namespace UE::AnimGenOffline
{
	float FAnimGenOfflineProgressSmoothing::Update(float ReportedProgress, uint64 JobSerial, double CurrentTimeSeconds)
	{
		ReportedProgress = FMath::Clamp(ReportedProgress, 0.0f, 1.0f);

		// Start fresh on the first paint of a generation, when another job took over between paints, and
		// when the bar restarts at zero, which covers the diffusion stage taking over from the load stage.
		if (!bProgressSmoothingActive || JobSerial != LastProgressJobSerial || ReportedProgress < LastReportedProgress)
		{
			bProgressSmoothingActive = true;
			LastProgressJobSerial = JobSerial;
			LastReportedProgress = ReportedProgress;
			LastReportedProgressStep = 0.0f;
			ProgressPerSecond = 0.0f;
			DisplayedProgress = ReportedProgress;
			LastReportedTimeSeconds = CurrentTimeSeconds;
			return DisplayedProgress;
		}

		if (ReportedProgress > LastReportedProgress)
		{
			const float StepSize = ReportedProgress - LastReportedProgress;
			const float StepSeconds = static_cast<float>(FMath::Max(CurrentTimeSeconds - LastReportedTimeSeconds, 0.001));

			// Blend the new instantaneous rate into the estimate, so jittery step timing cannot make
			// the extrapolation race ahead or crawl after a single unrepresentative step.
			const float InstantaneousRate = StepSize / StepSeconds;
			ProgressPerSecond = ProgressPerSecond > 0.0f ? FMath::Lerp(ProgressPerSecond, InstantaneousRate, 0.5f) : InstantaneousRate;
			LastReportedProgressStep = StepSize;
			LastReportedProgress = ReportedProgress;
			LastReportedTimeSeconds = CurrentTimeSeconds;
		}

		// Extrapolate at the estimated rate, but never lead the last report by more than one step, so a
		// slow step makes the bar ease into a hold instead of running past the real progress.
		const float ElapsedSeconds = static_cast<float>(CurrentTimeSeconds - LastReportedTimeSeconds);
		float PredictedProgress = LastReportedProgress + ProgressPerSecond * ElapsedSeconds;
		PredictedProgress = FMath::Min(PredictedProgress, LastReportedProgress + LastReportedProgressStep);
		PredictedProgress = FMath::Min(PredictedProgress, 1.0f);

		// Never move backwards while a job runs, so an overshoot holds until the real value catches up.
		DisplayedProgress = FMath::Max(DisplayedProgress, PredictedProgress);
		return DisplayedProgress;
	}

	void FAnimGenOfflineProgressSmoothing::Reset()
	{
		bProgressSmoothingActive = false;
	}
}
