// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MemoryGraphSeries.h"

namespace UE::Insights::MemoryProfiler
{

////////////////////////////////////////////////////////////////////////////////////////////////////
// FMemoryGraphSeries
////////////////////////////////////////////////////////////////////////////////////////////////////

INSIGHTS_IMPLEMENT_RTTI(FMemoryGraphSeries)

////////////////////////////////////////////////////////////////////////////////////////////////////

FString FMemoryGraphSeries::FormatValue(double Value) const
{
	const int64 ValueInt64 = static_cast<int64>(Value);
	if (ValueInt64 == 0)
	{
		return TEXT("0");
	}

	return FText::AsNumber(ValueInt64).ToString();
}

////////////////////////////////////////////////////////////////////////////////////////////////////

void FMemoryGraphSeries::ExpandRange(double& InOutMinValue, double& InOutMaxValue, double InValue)
{
	if (InValue < InOutMinValue)
	{
		InOutMinValue = InValue;
	}
	if (InValue > InOutMaxValue)
	{
		InOutMaxValue = InValue;
	}
}

////////////////////////////////////////////////////////////////////////////////////////////////////

} // namespace UE::Insights::MemoryProfiler
