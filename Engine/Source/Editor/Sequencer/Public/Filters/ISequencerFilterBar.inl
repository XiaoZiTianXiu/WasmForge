// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Filters/SequencerFilterBase.h"

template<typename InFilterClass>
TArray<TSharedRef<FSequencerFilterBase<InFilterClass>>> ISequencerFilterBar::GetCommonFilters() const
{
	TArray<TSharedRef<FSequencerFilterBase<InFilterClass>>> OutFilters;
	GetCommonFiltersImpl(*reinterpret_cast<TArray<TSharedPtr<void>>*>(&OutFilters));
	return OutFilters;
}
