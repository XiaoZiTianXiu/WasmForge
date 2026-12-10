// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TrackingAlignmentCalibrationProfile.h"
#include "GameFramework/Actor.h"

bool UTrackingAlignmentCalibrationProfile::CaptureSample(FTrackingAlignmentSample& NewSample)
{
	if (TrackerAActors.SourceActor.IsNull() || TrackerBActors.SourceActor.IsNull())
	{
		return false;
	}

	auto GetCapturedTransform = [](const FTrackingAlignmentActors& InActors) -> FTransform
		{
			AActor* SourceActor = InActors.SourceActor.LoadSynchronous();

			FTransform OutTransform = SourceActor->GetTransform();

			if (!InActors.OriginActor.IsNull())
			{
				const AActor* OriginActor = InActors.OriginActor.LoadSynchronous();
				OutTransform = OutTransform.GetRelativeTransform(OriginActor->GetTransform());
			}

			return OutTransform;
		};

	Modify();
	NewSample.TransformA = GetCapturedTransform(TrackerAActors);
	NewSample.TransformB = GetCapturedTransform(TrackerBActors);

	Samples.Add(NewSample);

	return true;
}

bool UTrackingAlignmentCalibrationProfile::RemoveSample(int32 AtIndex)
{
	if (AtIndex >= 0 && AtIndex < Samples.Num())
	{
		Modify();
		Samples.RemoveAt(AtIndex);
		return true;
	}

	return false;
}

void UTrackingAlignmentCalibrationProfile::ClearSamples()
{
	Modify();
	Samples.Empty();
}
