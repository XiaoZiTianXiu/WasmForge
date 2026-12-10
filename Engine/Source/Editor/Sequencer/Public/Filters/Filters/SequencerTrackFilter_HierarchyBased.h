// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Filters/SequencerTrackFilterBase.h"

namespace UE::Sequencer
{
/** Base class for filters that intend to implement FSequencerTrackFilter::Evaluate. */
class FSequencerTrackFilter_HierarchyBased : public FSequencerTrackFilter
{
public:
	
	FSequencerTrackFilter_HierarchyBased(ISequencerTrackFilters& InOutFilterInterface, TSharedPtr<FFilterCategory>&& InCategory)
		: FSequencerTrackFilter(InOutFilterInterface, MoveTemp(InCategory))
	{}

	// The new algorithm does not invoke PassesFilter. This is implement simply for completeness.
	virtual bool PassesFilter(TViewModelPtr<FViewModel> InItem) const override final
	{
		return PassesFilterState(Evaluate(InItem).ItemState);
	}

	// Subclasses must implement Evaluate
	virtual FFilterResult Evaluate(FSequencerTrackFilterType InItem) const override = 0;
};
}
