// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Geometry/DoodleGeoSmoothing.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"

namespace UE::Doodle
{
namespace Private
{
namespace
{

template<typename T>
void SmoothValues(TConstArrayView<T> InValues, int32 InBaseIndex, TArray<T>& OutValues)
{
	// No corner to cut
	if (InValues.Num() < 3)
	{
		OutValues.Reset(InValues.Num());
		OutValues.Append(InValues);
		return;
	}

	const int32 LastPointIndex = InValues.Num() - 1;

	// Only what a previous call already wrote can be kept, so anything past that has to be rebuilt
	const int32 BaseIndex = FMath::Clamp(InBaseIndex, 0, OutValues.Num());

	OutValues.SetNum(2 * LastPointIndex);

	if (BaseIndex == 0)
	{
		OutValues[0] = InValues[0];
	}

	const int32 StartPointIndex = FMath::Max(1, (BaseIndex + 1) / 2);

	for (int32 PointIndex = StartPointIndex; PointIndex < LastPointIndex; ++PointIndex)
	{
		constexpr float Alpha = 0.25f;
		OutValues[PointIndex * 2 - 1] = FMath::Lerp(InValues[PointIndex], InValues[PointIndex - 1], Alpha);
		OutValues[PointIndex * 2] = FMath::Lerp(InValues[PointIndex], InValues[PointIndex + 1], Alpha);
	}

	OutValues.Last() = InValues[LastPointIndex];
}

template<typename T>
void SmoothValues(TConstArrayView<T> InValues, int32 InCachedCount, TArrayView<TArray<T>> InOutResults)
{
	TConstArrayView<T> PassInput = InValues;

	int32 CachedIndex = InCachedCount - 1;
	for (TArray<T>& PassOutput : InOutResults)
	{
		// The last entry of the previous output held its endpoint, which more points replace
		CachedIndex = FMath::Min(2 * CachedIndex - 2, PassOutput.Num() - 2);
		SmoothValues(PassInput, CachedIndex + 1, PassOutput);
		PassInput = PassOutput;
	}
}

} // Anonymous namespace
} // Private

void SmoothPoints(TConstArrayView<FVector2f> InPoints, int32 InCachedPointCount, TArrayView<TArray<FVector2f>> InOutResults)
{
	Private::SmoothValues(InPoints, InCachedPointCount, InOutResults);
}

void SmoothPointScalars(TConstArrayView<float> InValues, int32 InCachedValueCount, TArrayView<TArray<float>> InOutResults)
{
	Private::SmoothValues(InValues, InCachedValueCount, InOutResults);
}

} // UE::Doodle
