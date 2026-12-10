// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Filters/SequencerFilterAreaConfig.h"

void FSequencerFilterAreaConfig::SetIsFilterBarVisible(bool bNewIsVisible)
{
	bIsFilterBarVisible = bNewIsVisible;
}

bool FSequencerFilterAreaConfig::IsFilterBarVisible() const
{
	return bIsFilterBarVisible;
}

void FSequencerFilterAreaConfig::SetPreserveFiltersOnUnlink(bool bValue)
{
	bPreserveFiltersOnUnlink = bValue;
}

bool FSequencerFilterAreaConfig::GetPreserveFiltersOnUnlink() const
{
	return bPreserveFiltersOnUnlink;
}

void FSequencerFilterAreaConfig::SetIsLinkedFiltering(bool bValue)
{
	bIsLinkedFiltering = bValue;
}

bool FSequencerFilterAreaConfig::IsLinkedFiltering() const
{
	return bIsLinkedFiltering;
}
