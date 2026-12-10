// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "GaussianSplatDefinitions.h"

#include "GaussianSplatCommon.generated.h"

GAUSSIANSPLAT_API DECLARE_LOG_CATEGORY_EXTERN(LogGaussianSplat, Log, All);

// Coordinate space used for SH evaluation.
UENUM()
enum class EGaussianSplatCoordinateSpace : uint8
{
	// Unreal's native space (Left Handed, X=Forward, Y=Right, Z=Up)
	LH_FRU UMETA(DisplayName = "Unreal Native (LH X=Forward Y=Right Z=Up)"),

	// Right Handed, X=Right, Y=Up, Z=Back. Generally from SPZ splat files.
	RH_RUB UMETA(DisplayName = "Right Handed - X=Right Y=Up Z=Back"),

	// Right Handed, X=Right, Y=Down, Z=Forward. Generally from COLMAP PLY splat files.
	RH_RDF UMETA(DisplayName = "Right Handed - X=Right Y=Down Z=Forward"),
};

// Splat cluster grouping
UENUM()
enum class EGaussianSplatClusterGrouping : uint8
{
	// Upgraded to Sequential when building runtime data
	None UMETA(Hidden),

	// Sequential grouping
	Sequential UMETA(DisplayName = "Sequential"),
};

UENUM()
enum class EGaussianSplatAggregation : uint8
{
	// Unweighted average
	Average UMETA(DisplayName = "Average"),

	// Moment preserving, weighted by opacity and footprint.
	MomentPreserving UMETA(DisplayName = "Moment Preserving"),
};

namespace GaussianSplatCommon
{
	static constexpr int32 MaxSupportedSHDegree = 3;
	static constexpr float SplatBoundsScale = UE_SQRT_2 * GAUSSIAN_SPLAT_RADIUS;
	static constexpr int32 MinSplatsPerCluster = 16;
	static constexpr int32 MaxSplatsPerCluster = 1024;

	inline int32 GetSHDimension(int32 SHDegree)
	{
		check(SHDegree >= 0 && SHDegree <= MaxSupportedSHDegree);
		return (SHDegree + 1) * (SHDegree + 1);
	}
}
