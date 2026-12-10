// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#define UE_API ANIMGENOFFLINE_API

struct FAnimGenOfflineReductionSettings;

namespace UE::AnimGenOffline
{
	class UE_API FAnimGenOfflineSplineHelpers
	{
	public:
		// Linear polyline points.
		struct FLinearSplinePoint
		{
			FVector Position;
			FQuat Rotation;
		};

		// The point reduction settings.
		struct FReductionSettings
		{
			// The maximum allowed positional error, in distance units (cm).
			double MaxPositionError = 0.1;

			// The maximum allowed rotational error, in degrees.
			double MaxRotationError = 0.1;

			// Shall we take the rotations into account during reduction? Set this to false to ignore rotation values.
			bool bUseRotations = true;
		};

		// Reduce a set of points on a linear poly line.
		// OutKeptIndices receives, when given, the index in InPoints of every point that is kept.
		static void ReducePointsLinear(const TArray<FLinearSplinePoint>& InPoints,
		                               TArray<FLinearSplinePoint>& OutPoints,
		                               const FReductionSettings& ReductionSettings,
		                               TArray<int32>* OutKeptIndices = nullptr);

		// Reduce a set of transforms that form a poly line in place. A reduction that runs keeps position and rotation and gives unit scale.
		// OutKeptIndices receives, when given, the index every kept transform had before the reduction.
		static void ReduceTransformsLinear(TArray<FTransform>& Transforms, const FReductionSettings& ReductionSettings,
		                                   TArray<int32>* OutKeptIndices = nullptr);
		static void ReduceTransformsLinear(TArray<FTransform>& Transforms, const FAnimGenOfflineReductionSettings& ReductionSettings,
		                                   TArray<int32>* OutKeptIndices = nullptr);
	};
} // namespace UE::AnimGenOffline

#undef UE_API
