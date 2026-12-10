// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Delegates/DelegateCombinations.h"

// TraceInsights
#include "Insights/ViewModels/GraphSeries.h"

class FTimingTrackViewport;

namespace UE::Insights::TimingProfiler
{

class FTimingGraphTrack;

/** The delegate to be invoked when a series visibility is changed. */
DECLARE_MULTICAST_DELEGATE_OneParam(FSeriesVisibilityChangedDelegate, bool bOnOff);

class FTimingGraphSeries : public FGraphSeries
{
	INSIGHTS_DECLARE_RTTI(FTimingGraphSeries, FGraphSeries)

public:
	FTimingGraphSeries() {}
	virtual ~FTimingGraphSeries() = default;

	virtual bool IsTimer(uint32 TimerId) const { return false; }
	virtual bool IsTimeUnit() const { return false; }

	virtual void SetVisibility(bool bOnOff) override;
	//virtual FString FormatValue(double Value) const override;
	virtual void Update(FTimingGraphTrack& GraphTrack, const FTimingTrackViewport& Viewport) = 0;

public:
	FSeriesVisibilityChangedDelegate VisibilityChangedDelegate;
};

} // namespace UE::Insights::TimingProfiler
