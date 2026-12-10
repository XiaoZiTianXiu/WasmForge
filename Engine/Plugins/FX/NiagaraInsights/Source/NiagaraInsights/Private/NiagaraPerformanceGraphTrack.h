// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Insights/ViewModels/GraphTrack.h"

class FGraphSeries;

namespace UE::NiagaraInsights
{

class FNiagaraTimingViewSession;

class FNiagaraPerformanceGraphTrack : public FGraphTrack
{
	using Super = FGraphTrack;

	INSIGHTS_DECLARE_RTTI(FNiagaraPerformanceGraphTrack, FGraphTrack)

public:
	explicit FNiagaraPerformanceGraphTrack(const FNiagaraTimingViewSession& InSharedData);

	// BEGIN: FGraphTrack interface
	virtual void Update(const ITimingTrackUpdateContext& Context) override;
	virtual void InitTooltip(FTooltipDrawState& InOutTooltip, const ITimingEvent& InTooltipEvent) const override;
	// END: FGraphTrack interface

private:
	const FNiagaraTimingViewSession&	SharedData;
	TSharedPtr<FGraphSeries>			GameTimeSeries;
	TSharedPtr<FGraphSeries>			RenderTimeSeries;
	TSharedPtr<FGraphSeries>			GpuTimeSeries;
	TSharedPtr<FGraphSeries>			MemoryUsageSeries;
};

} //namespace UE::NiagaraInsights
