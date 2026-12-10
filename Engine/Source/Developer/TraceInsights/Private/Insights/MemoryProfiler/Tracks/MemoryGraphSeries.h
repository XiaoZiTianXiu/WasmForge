// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

// TraceInsights
#include "Insights/ViewModels/GraphSeries.h"
#include "Insights/ViewModels/GraphTrack.h"

namespace UE::Insights::MemoryProfiler
{

class FMemoryGraphSeries : public FGraphSeries
{
	INSIGHTS_DECLARE_RTTI(FMemoryGraphSeries, FGraphSeries)

public:
	FMemoryGraphSeries()
	{
	}
	virtual ~FMemoryGraphSeries() = default;

	virtual FString FormatValue(double Value) const override;
	virtual void PreUpdate(FGraphTrack& GraphTrack, const FTimingTrackViewport& Viewport) = 0;
	virtual void Update(FGraphTrack& GraphTrack, const FTimingTrackViewport& Viewport) = 0;

	double GetMinValue() const { return MinValue; }
	double GetMaxValue() const { return MaxValue; }
	void SetValueRange(double Min, double Max) { MinValue = Min; MaxValue = Max; }

protected:
	static void ExpandRange(double& InOutMinValue, double& InOutMaxValue, double InValue);

private:
	double MinValue = 0.0;
	double MaxValue = 0.0;
};

} // namespace UE::Insights::MemoryProfiler
