// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ISequencerFilterBar.h"

class FSequencerTrackFilter_HideIsolate;
class FSequencerTrackFilter;
class FSequencerTrackFilter_CustomText;
struct FSequencerFilterData;

class ISequencerTrackFilters : public ISequencerFilterBar
{
public:
	virtual ~ISequencerTrackFilters() override = default;

	virtual bool IsFilterEnabled(TSharedRef<FSequencerTrackFilter> InFilter) const = 0;
	virtual bool SetFilterEnabled(const TSharedRef<FSequencerTrackFilter> InFilter, const bool bInEnabled, const bool bInRequestFilterUpdate = true) = 0;

	virtual bool IsFilterActive(const TSharedRef<FSequencerTrackFilter> InFilter) const = 0;
	virtual bool SetFilterActive(const TSharedRef<FSequencerTrackFilter>& InFilter, const bool bInActive, const bool bInRequestFilterUpdate = true) = 0;

	virtual bool AddCustomTextFilter(const TSharedRef<FSequencerTrackFilter_CustomText>& InFilter, const bool bInAddToConfig) = 0;
	virtual bool RemoveCustomTextFilter(const TSharedRef<FSequencerTrackFilter_CustomText>& InFilter, const bool bInAddToConfig) = 0;
	
	virtual TSharedRef<FSequencerTrackFilter_HideIsolate> GetHideIsolateFilter() const = 0;
	virtual void HideSelectedTracks() = 0;
	virtual void IsolateSelectedTracks() = 0;

	virtual void ShowOnlyLocationCategoryGroups() = 0;
	virtual void ShowOnlyRotationCategoryGroups() = 0;
	virtual void ShowOnlyScaleCategoryGroups() = 0;

	virtual bool HasSelectedTracks() const = 0;

	/** @return Filter data driving the view, with all active filters respected, including isolation.
	 * The data is mutable so filters can cache resolved tracks and objects during evaluation. */
	virtual FSequencerFilterData& GetFilterData() = 0;

	/** @return Filter data suitable for keying. Isolation is view-only and is ignored, while all other filters are respected.
	 * Computed on demand and cached until the next filter update. */
	virtual const FSequencerFilterData& GetFilterDataForKeying() = 0;
};
