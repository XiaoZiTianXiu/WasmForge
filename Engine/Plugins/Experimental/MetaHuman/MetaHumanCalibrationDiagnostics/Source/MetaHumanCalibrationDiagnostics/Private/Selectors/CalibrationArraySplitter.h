// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"

class UCameraCalibration;

namespace UE::MetaHuman
{

/**
 * Splits a calibration array into roughly-equal contiguous views.
 * The first (SourceArray.Num() % InNumberOfChunks) views get one extra element.
 * InNumberOfChunks is clamped to SourceArray.Num().
 */
TArray<TArrayView<UCameraCalibration* const>> SplitCalibrationArrayToViews(const TArray<UCameraCalibration*>& SourceArray, int32 InNumberOfChunks);

} // namespace UE::MetaHuman
