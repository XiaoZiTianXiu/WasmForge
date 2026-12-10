// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#include "Templates/SharedPointer.h"

// TraceInsights
#include "Insights/ITimingViewExtender.h"

namespace TraceServices
{
	class IAnalysisSession;
}

namespace UE::Insights::TimingProfiler
{

class FTimingRegionsTrack;
class STimingView;

////////////////////////////////////////////////////////////////////////////////////////////////////

class FTimingRegionsSharedState : public Timing::ITimingViewExtender, public TSharedFromThis<FTimingRegionsSharedState>
{
	friend class FTimingRegionsTrack;

public:
	explicit FTimingRegionsSharedState(STimingView* InTimingView);
	virtual ~FTimingRegionsSharedState() override = default;

	//////////////////////////////////////////////////
	// ITimingViewExtender interface

	virtual void OnBeginSession(Timing::ITimingViewSession& InSession) override;
	virtual void OnEndSession(Timing::ITimingViewSession& InSession) override;
	UE_DEPRECATED_OVERRIDE(5.7, "Use newer Tick overload taking TimingViewExtenderTickParams. Be advised that one can be called with a null AnalysisSession.")
	virtual void Tick(Timing::ITimingViewSession& InSession, const TraceServices::IAnalysisSession& InAnalysisSession) override;
	virtual void ExtendOtherTracksFilterMenu(Timing::ITimingViewSession& InSession, FMenuBuilder& InOutMenuBuilder) override;

	//////////////////////////////////////////////////

	void BindCommands();

	bool IsRegionsTrackVisible() const { return bShowHideRegionsTrack; }
	void ShowHideRegionsTrack();
	bool ShouldColorRegionsByCategory() const { return bColorRegionsByCategory; }
	void ToggleColorRegionsByCategory();
	bool ShouldCreateRegionTracksByCategory() const { return bCreateRegionTracksByCategory; }
	void ToggleShouldCreateRegionTracksByCategory();

private:
	/// creates/destroys AllRegions/per-category tracks to make sure they match with bCreateRegionTracksByCategory
	void CreateRequiredTracks();

	STimingView* TimingView = nullptr;

	// unfiltered view
	TSharedPtr<FTimingRegionsTrack> AllRegionsTrack;
	// filtered views/tracks per category
	TMap<const TCHAR*, TSharedPtr<FTimingRegionsTrack>, FDefaultSetAllocator, TStringPointerMapKeyFuncs_DEPRECATED<const TCHAR*, TSharedPtr<FTimingRegionsTrack>>> TimingRegionTracksPerCategory;

	bool bShowHideRegionsTrack = true;
	bool bColorRegionsByCategory = false;
	bool bCreateRegionTracksByCategory = true;
};

////////////////////////////////////////////////////////////////////////////////////////////////////

} // namespace UE::Insights::TimingProfiler
