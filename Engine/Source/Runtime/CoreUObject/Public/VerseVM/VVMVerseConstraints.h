// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <limits>

#include "VVMVerseConstraints.generated.h"

USTRUCT()
struct FVerseIntConstraints
{
	GENERATED_BODY()

	UPROPERTY()
	TOptional<int64> ClampMin;

	UPROPERTY()
	TOptional<int64> ClampMax;
};

USTRUCT()
struct FVerseDoubleConstraints
{
	GENERATED_BODY()

	// See CFloatType::IsIntrinsicFloatType
	UPROPERTY()
	double ClampMin = -std::numeric_limits<double>::infinity();

	UPROPERTY()
	double ClampMax = std::numeric_limits<double>::quiet_NaN();
};
