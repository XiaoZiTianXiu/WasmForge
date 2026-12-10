// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Range.h"
#include "FixedSampledSequenceView.h"

class IFixedSampledSequenceViewProvider
{
public:
	virtual ~IFixedSampledSequenceViewProvider() = default;
	virtual FFixedSampledSequenceView RequestSequenceView(const TRange<double> DataRatioRange) = 0;
};