// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Insights/ViewModels/TimingEventsTrack.h"

class FWorldStreamingTimingViewExtender;

class FWorldStreamingTrack : public FTimingEventsTrack
{
public:
	explicit FWorldStreamingTrack(FWorldStreamingTimingViewExtender& InExtender);
	virtual ~FWorldStreamingTrack() override = default;

	virtual void BuildDrawState(ITimingEventsTrackDrawStateBuilder& Builder, const ITimingTrackUpdateContext& Context) override;

private:
	FWorldStreamingTimingViewExtender& Extender;
};