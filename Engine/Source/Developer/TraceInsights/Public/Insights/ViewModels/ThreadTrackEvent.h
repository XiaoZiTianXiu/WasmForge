// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

// TraceInsights
#include "Insights/ViewModels/TimingEvent.h"

#define UE_API TRACEINSIGHTS_API

////////////////////////////////////////////////////////////////////////////////////////////////////

class FThreadTrackEvent : public FTimingEvent
{
	INSIGHTS_DECLARE_RTTI(FThreadTrackEvent, FTimingEvent, UE_API)

public:
	UE_API FThreadTrackEvent(const TSharedRef<const FBaseTimingTrack> InTrack, double InStartTime, double InEndTime, uint32 InDepth);
	virtual ~FThreadTrackEvent() = default;

	UE_API uint32 GetTimerIndex() const;
	UE_API void SetTimerIndex(uint32 InTimerIndex);

	UE_API uint32 GetTimerId() const;
	UE_API void SetTimerId(uint32 InTimerId);

private:
	uint32 TimerIndex = 0;
};

////////////////////////////////////////////////////////////////////////////////////////////////////

#undef UE_API
