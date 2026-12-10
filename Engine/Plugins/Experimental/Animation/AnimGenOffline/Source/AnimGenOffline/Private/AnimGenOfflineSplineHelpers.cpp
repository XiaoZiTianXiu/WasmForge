// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineSplineHelpers.h"
#include "AnimGenOfflineTrajectoryGenerator.h"
#include "AnimGenOfflineLog.h"

namespace UE::AnimGenOffline
{
	namespace
	{
		// Compute the perpendicular distance from a point to a line segment.
		// Returns the distance and the interpolation alpha (0..1) along the segment.
		double ComputePointToSegmentDistance(const FVector& Point,
		                                     const FVector& SegmentStart,
		                                     const FVector& SegmentEnd,
		                                     double& OutAlpha)
		{
			const FVector SegmentDirection = SegmentEnd - SegmentStart;
			const double SegmentLengthSquared = SegmentDirection.SizeSquared();

			if (SegmentLengthSquared < UE_DOUBLE_SMALL_NUMBER)
			{
				OutAlpha = 0.0;
				return FVector::Dist(Point, SegmentStart);
			}

			const FVector StartToPoint = Point - SegmentStart;
			OutAlpha = FMath::Clamp(FVector::DotProduct(StartToPoint, SegmentDirection) / SegmentLengthSquared, 0.0, 1.0);

			const FVector ClosestPoint = SegmentStart + OutAlpha * SegmentDirection;
			return FVector::Dist(Point, ClosestPoint);
		}

		// Compute the angular error between a rotation and the interpolated rotation along a segment.
		double ComputeRotationError(const FQuat& Rotation,
		                            const FQuat& SegmentStartRotation,
		                            const FQuat& SegmentEndRotation,
		                            double Alpha)
		{
			// Ensure end rotation is in the same hemisphere as start rotation for proper slerp.
			// When quaternions are in opposite hemispheres (dot < 0), slerp takes the long path.
			FQuat EndRotationAdjusted = SegmentEndRotation;
			if ((SegmentStartRotation | SegmentEndRotation) < 0.0)
			{
				EndRotationAdjusted = -SegmentEndRotation;
			}

			// Slerp to get the expected rotation at this alpha.
			const FQuat InterpolatedRotation = FQuat::Slerp(SegmentStartRotation, EndRotationAdjusted, Alpha);

			// Ensure the actual rotation is in the same hemisphere as the interpolated rotation.
			FQuat RotationAdjusted = Rotation;
			if ((InterpolatedRotation | Rotation) < 0.0)
			{
				RotationAdjusted = -Rotation;
			}

			// Compute angular distance between actual and interpolated rotation.
			// The angular distance is the angle of the rotation needed to go from one to the other.
			const FQuat DeltaRotation = InterpolatedRotation.Inverse() * RotationAdjusted;
			return DeltaRotation.GetAngle();
		}


		// Douglas-Peucker reduction using an explicit stack to avoid stack overflow on large datasets.
		// Marks kept points in OutKeepFlags. MaxRotationErrorRadians is pre-converted from degrees.
		void DouglasPeuckerIterative(const TArray<FAnimGenOfflineSplineHelpers::FLinearSplinePoint>& Points,
		                             int32 StartIndex,
		                             int32 EndIndex,
		                             const FAnimGenOfflineSplineHelpers::FReductionSettings& Settings,
		                             double MaxRotationErrorRadians,
		                             TArray<bool>& OutKeepFlags)
		{
			// Struct to hold pending ranges to process.
			struct FPendingRange
			{
				int32 StartIndex;
				int32 EndIndex;
			};

			// Use TArray as an explicit stack.
			TArray<FPendingRange> PendingRanges;
			PendingRanges.Reserve(FMath::CeilLogTwo(Points.Num()) * 2); // Approximate stack size for balanced splits.
			PendingRanges.Add({StartIndex, EndIndex});

			while (PendingRanges.Num() > 0)
			{
				const FPendingRange CurrentRange = PendingRanges.Pop(EAllowShrinking::No);
				const int32 RangeStart = CurrentRange.StartIndex;
				const int32 RangeEnd = CurrentRange.EndIndex;

				if (RangeEnd <= RangeStart + 1)
				{
					// No points between start and end to evaluate.
					continue;
				}

				const FVector& StartPosition = Points[RangeStart].Position;
				const FVector& EndPosition = Points[RangeEnd].Position;
				const FQuat& StartRotation = Points[RangeStart].Rotation;
				const FQuat& EndRotation = Points[RangeEnd].Rotation;

				// Find the point with maximum error between start and end.
				double MaxPositionError = 0.0;
				double MaxRotationError = 0.0;
				int32 MaxErrorIndex = -1;

				for (int32 PointIndex = RangeStart + 1; PointIndex < RangeEnd; ++PointIndex)
				{
					const FAnimGenOfflineSplineHelpers::FLinearSplinePoint& CurrentPoint = Points[PointIndex];

					double Alpha = 0.0;
					const double PositionError = ComputePointToSegmentDistance(CurrentPoint.Position, StartPosition, EndPosition, Alpha);

					double RotationError = 0.0;
					if (Settings.bUseRotations)
					{
						RotationError = ComputeRotationError(CurrentPoint.Rotation, StartRotation, EndRotation, Alpha);
					}

					// Check if this point exceeds either threshold.
					// We track the point with the largest relative excess over threshold.
					const bool bExceedsPositionThreshold = PositionError > Settings.MaxPositionError;
					const bool bExceedsRotationThreshold = Settings.bUseRotations && (RotationError > MaxRotationErrorRadians);

					if (bExceedsPositionThreshold || bExceedsRotationThreshold)
					{
						// Use normalized error ratios to find the worst offender.
						// Guard against division by zero. If threshold is zero, any error is considered infinite.
						const double NormalizedPositionError = (Settings.MaxPositionError > UE_DOUBLE_SMALL_NUMBER)
							? (PositionError / Settings.MaxPositionError)
							: ((PositionError > 0.0)
								? MAX_dbl
								: 0.0);
						const double NormalizedRotationError = (Settings.bUseRotations && MaxRotationErrorRadians > UE_DOUBLE_SMALL_NUMBER)
							? (RotationError / MaxRotationErrorRadians)
							: ((Settings.bUseRotations && RotationError > 0.0)
								? MAX_dbl
								: 0.0);
						const double CombinedNormalizedError = FMath::Max(NormalizedPositionError, NormalizedRotationError);

						const double CurrentMaxNormalizedPositionError = (Settings.MaxPositionError > UE_DOUBLE_SMALL_NUMBER)
							? (MaxPositionError / Settings.MaxPositionError)
							: ((MaxPositionError > 0.0)
								? MAX_dbl
								: 0.0);
						const double CurrentMaxNormalizedRotationError = (Settings.bUseRotations && MaxRotationErrorRadians > UE_DOUBLE_SMALL_NUMBER)
							? (MaxRotationError / MaxRotationErrorRadians)
							: ((Settings.bUseRotations && MaxRotationError > 0.0)
								? MAX_dbl
								: 0.0);
						const double CurrentMaxNormalizedError = FMath::Max(CurrentMaxNormalizedPositionError, CurrentMaxNormalizedRotationError);

						if (CombinedNormalizedError > CurrentMaxNormalizedError)
						{
							MaxPositionError = PositionError;
							MaxRotationError = RotationError;
							MaxErrorIndex = PointIndex;
						}
					}
				}

				if (MaxErrorIndex != -1)
				{
					OutKeepFlags[MaxErrorIndex] = true;
					PendingRanges.Add({RangeStart, MaxErrorIndex});
					PendingRanges.Add({MaxErrorIndex, RangeEnd});
				}
				// If no point exceeds the threshold, all intermediate points can be removed.
			}
		}
	}

	void FAnimGenOfflineSplineHelpers::ReducePointsLinear(const TArray<FLinearSplinePoint>& InPoints,
	                                                      TArray<FLinearSplinePoint>& OutPoints,
	                                                      const FReductionSettings& ReductionSettings,
	                                                      TArray<int32>* OutKeptIndices)
	{
		OutPoints.Reset();
		if (OutKeptIndices)
		{
			OutKeptIndices->Reset();
		}

		const int32 NumPoints = InPoints.Num();
		if (NumPoints <= 2)
		{
			OutPoints = InPoints;
			if (OutKeptIndices)
			{
				OutKeptIndices->Reserve(NumPoints);
				for (int32 PointIndex = 0; PointIndex < NumPoints; ++PointIndex)
				{
					OutKeptIndices->Add(PointIndex);
				}
			}
			return;
		}

		TArray<bool> KeepFlags;
		KeepFlags.SetNumZeroed(NumPoints);
		KeepFlags[0] = true;
		KeepFlags[NumPoints - 1] = true;

		// Convert rotation error from degrees to radians once.
		const double MaxRotationErrorRadians = FMath::DegreesToRadians(ReductionSettings.MaxRotationError);

		DouglasPeuckerIterative(InPoints, 0, NumPoints - 1, ReductionSettings, MaxRotationErrorRadians, KeepFlags);

		OutPoints.Reserve(NumPoints); // Worst case, though typically much smaller.
		if (OutKeptIndices)
		{
			OutKeptIndices->Reserve(NumPoints);
		}
		for (int32 PointIndex = 0; PointIndex < NumPoints; ++PointIndex)
		{
			if (KeepFlags[PointIndex])
			{
				OutPoints.Add(InPoints[PointIndex]);
				if (OutKeptIndices)
				{
					OutKeptIndices->Add(PointIndex);
				}
			}
		}
		OutPoints.Shrink();
	}

	// Reduce the transforms in place. Scale is not carried through the reduction, the rebuilt transforms
	// all come out with unit scale.
	void FAnimGenOfflineSplineHelpers::ReduceTransformsLinear(TArray<FTransform>& Transforms, const FReductionSettings& ReductionSettings,
	                                                          TArray<int32>* OutKeptIndices)
	{
		TArray<FLinearSplinePoint> SplinePoints;
		SplinePoints.SetNum(Transforms.Num());
		for (int32 PointIndex = 0; PointIndex < Transforms.Num(); ++PointIndex)
		{
			SplinePoints[PointIndex].Position = Transforms[PointIndex].GetLocation();
			SplinePoints[PointIndex].Rotation = Transforms[PointIndex].GetRotation();
		}

		TArray<FLinearSplinePoint> ReducedPoints;
		ReducePointsLinear(SplinePoints, ReducedPoints, ReductionSettings, OutKeptIndices);

		Transforms.SetNum(ReducedPoints.Num());
		for (int32 PointIndex = 0; PointIndex < ReducedPoints.Num(); ++PointIndex)
		{
			Transforms[PointIndex] = FTransform(ReducedPoints[PointIndex].Rotation, ReducedPoints[PointIndex].Position);
		}

		UE_LOGFMT(LogAnimGenOffline, Verbose, "FAnimGenOfflineSplineHelpers::ReduceTransformsLinear() - Transforms reduced from {FromCount} to {ToCount} items.",
			SplinePoints.Num(), ReducedPoints.Num());
	}

	void FAnimGenOfflineSplineHelpers::ReduceTransformsLinear(TArray<FTransform>& Transforms,
	                                                          const FAnimGenOfflineReductionSettings& ReductionSettings,
	                                                          TArray<int32>* OutKeptIndices)
	{
		if (!ReductionSettings.bReduceSplinePoints)
		{
			// Without a reduction every transform is kept at the index it has.
			if (OutKeptIndices)
			{
				const int32 NumTransforms = Transforms.Num();
				OutKeptIndices->Reset(NumTransforms);
				for (int32 TransformIndex = 0; TransformIndex < NumTransforms; ++TransformIndex)
				{
					OutKeptIndices->Add(TransformIndex);
				}
			}
			return;
		}

		FReductionSettings Settings;
		Settings.bUseRotations = true;
		Settings.MaxPositionError = ReductionSettings.MaxPositionError;
		Settings.MaxRotationError = ReductionSettings.MaxRotationError;
		ReduceTransformsLinear(Transforms, Settings, OutKeptIndices);
	}
} // namespace UE::AnimGenOffline
