// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "HAL/Platform.h"
#include "Math/MathFwd.h"
#include "Misc/CoreMiscDefines.h"

#define UE_API DOODLE_API

namespace UE::Doodle
{

/**
 * Runs one Chaikin pass per entry of InOutResults, each over the result of the one before it, the last entry holding the final result.
 * Only the tail that the points past InCachedPointCount reach is rebuilt, so the entries have to be kept between calls.
 */
UE_INTERNAL UE_API void SmoothPoints(TConstArrayView<FVector2f> InPoints, int32 InCachedPointCount, TArrayView<TArray<FVector2f>> InOutResults);

/** Smooths per point values, e.g. pressures, the way SmoothPoints smooths their points */
UE_INTERNAL UE_API void SmoothPointScalars(TConstArrayView<float> InValues, int32 InCachedValueCount, TArrayView<TArray<float>> InOutResults);

} // UE::Doodle

#undef UE_API
