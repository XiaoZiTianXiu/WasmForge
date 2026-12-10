// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class SWidget;
class UToolMenu;

namespace UE::SequenceNavigator
{

class FNavigationToolFilter;

class FNavigationToolFilterContextMenu : public TSharedFromThis<FNavigationToolFilterContextMenu>
{
public:
	TSharedRef<SWidget> CreateMenuWidget(const TSharedRef<FNavigationToolFilter>& InFilter);

protected:
	void PopulateMenu(UToolMenu* const InMenu);

	void PopulateFilterOptionsSection(UToolMenu& InMenu);
	void PopulateCustomFilterOptionsSection(UToolMenu& InMenu);
	void PopulateBulkOptionsSection(UToolMenu& InMenu);

	void OnDisableFilter();
	void OnResetFilters();

	void OnActivateWithFilterException();

	void OnActivateAllFilters(const bool bInActivate);

	void OnEditFilter();
	void OnDeleteFilter();

	const TSharedPtr<FNavigationToolFilter> GetFilter() const;

	TWeakPtr<FNavigationToolFilter> WeakFilter;
};

} // namespace UE::SequenceNavigator
