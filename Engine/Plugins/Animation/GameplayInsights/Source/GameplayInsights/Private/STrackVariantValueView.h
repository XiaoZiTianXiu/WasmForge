// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

class FBaseTimingTrack;
namespace TraceServices { class IAnalysisSession; }
namespace UE::Insights::Timing { class ITimingViewSession; }
namespace UE::Insights::Timing { enum class ETimeChangedFlags; }
class SVariantValueView;

// Wrapper for a variant value view for a track
class STrackVariantValueView : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(STrackVariantValueView) {}

	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<FBaseTimingTrack>& InTimingTrack, UE::Insights::Timing::ITimingViewSession& InTimingViewSession, const TraceServices::IAnalysisSession& InAnalysisSession);

	TSharedPtr<FBaseTimingTrack> GetTimingTrack() const { return TimingTrack.Pin(); }

private:
	// Handle the time marker being scrubbed
	void HandleTimeMarkerChanged(UE::Insights::Timing::ETimeChangedFlags InFlags, double InTimeMarker);

private:
	TWeakPtr<FBaseTimingTrack> TimingTrack;

	TSharedPtr<SVariantValueView> VariantValueView;

	const TraceServices::IAnalysisSession* AnalysisSession;
};
