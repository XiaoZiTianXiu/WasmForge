// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class FSequencerTrackFilter;
class SWidget;
class UToolMenu;

class FSequencerTrackFilterContextMenu : public TSharedFromThis<FSequencerTrackFilterContextMenu>
{
public:
	TSharedRef<SWidget> CreateMenuWidget(const TSharedRef<FSequencerTrackFilter>& InFilter);

protected:
	void PopulateMenu(UToolMenu* const InMenu);

	void PopulateFilterOptionsSection(UToolMenu& InMenu);
	void PopulateCustomFilterOptionsSection(UToolMenu& InMenu);
	void PopulateBulkOptionsSection(UToolMenu& InMenu);

	FText GetFilterDisplayName() const;

	void OnDisableFilter();

	void OnActivateWithFilterException();

	void OnActivateAllFilters(const bool bInActivate);

	void OnEditFilter();
	void OnDeleteFilter();

	const TSharedPtr<FSequencerTrackFilter> GetFilter() const;

	TWeakPtr<FSequencerTrackFilter> WeakFilter;
};
