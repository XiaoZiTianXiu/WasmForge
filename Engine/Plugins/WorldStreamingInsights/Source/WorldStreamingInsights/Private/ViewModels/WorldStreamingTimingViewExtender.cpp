// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ViewModels/WorldStreamingTimingViewExtender.h"

#include "ViewModels/WorldStreamingTrack.h"

#include "Insights/ITimingViewSession.h"
#include "Insights/SpatialProfiler/ISpatialPlotViewExtender.h"

void FWorldStreamingTimingViewExtender::OnBeginSession(UE::Insights::Timing::ITimingViewSession& InSession)
{
	if (!IsSessionSupported(InSession))
	{
		return;
	}

	WorldStreamingTrack.Reset();
}

void FWorldStreamingTimingViewExtender::OnEndSession(UE::Insights::Timing::ITimingViewSession& InSession)
{
	if (!IsSessionSupported(InSession))
	{
		return;
	}

	AnalysisSession = nullptr;
	WorldStreamingTrack.Reset();
}

void FWorldStreamingTimingViewExtender::Tick(const UE::Insights::Timing::FTimingViewExtenderTickParams& InParams)
{
	if (!IsSessionSupported(InParams.Session))
	{
		return;
	}

	AnalysisSession = InParams.AnalysisSession;

	if (AnalysisSession && !WorldStreamingTrack)
	{
		WorldStreamingTrack = MakeShared<FWorldStreamingTrack>(*this);
		WorldStreamingTrack->SetOrder(FTimingTrackOrder::First);
		WorldStreamingTrack->SetVisibilityFlag(true);
		InParams.Session.AddScrollableTrack(WorldStreamingTrack);
	}
}

const TraceServices::IAnalysisSession* FWorldStreamingTimingViewExtender::GetAnalysisSession() const
{
	return AnalysisSession;
}

bool FWorldStreamingTimingViewExtender::IsSessionSupported(UE::Insights::Timing::ITimingViewSession& InSession) const
{
	return InSession.GetName() == UE::Insights::SpatialProfiler::SpatialProfilerTabId;
}