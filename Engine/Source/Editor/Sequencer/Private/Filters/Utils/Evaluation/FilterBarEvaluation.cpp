// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FilterBarEvaluation.h"

#include "Filters/SequencerTrackFilterBase.h"
#include "Filters/Filters/SequencerTrackFilter_HideIsolate.h"
#include "Filters/Filters/SequencerTrackFilter_Text.h"

namespace UE::Sequencer
{
void InvokePreFilter(const FSequencerFilterContext& InFilters)
{
	if (InFilters.TextFilter)
	{
		InFilters.TextFilter.GetValue()->OnPreFilter();
	}
	
	if (InFilters.HideIsolate)
	{
		InFilters.HideIsolate.GetValue()->OnPreFilter();
	}
	
	for (const TNotNull<FSequencerTrackFilter*> CustomTextFilter : InFilters.CustomTextFilters)
	{
		CustomTextFilter->OnPreFilter();
	}
	
	for (const TNotNull<FSequencerTrackFilter*> CommonFilter : InFilters.CommonFilters)
	{
		CommonFilter->OnPreFilter();
	}
	
	for (const TNotNull<FSequencerTrackFilter*> InternalFilter : InFilters.InternalFilters)
	{
		InternalFilter->OnPreFilter();
	}
}

namespace FilterEval
{

template<typename TFilter> requires std::is_base_of_v<FSequencerTrackFilter, TFilter>
static EItemFilterState EvaluateFilter(
	const TViewModelPtr<IOutlinerExtension>& InItem, 
	const TOptional<TNotNull<TFilter*>> InFilter,
	FRecursiveFilterOverrides& InOverrides
	)
{
	return InFilter ? EvaluateSingle(InItem, *InFilter.GetValue(), InOverrides) : EItemFilterState::DoNotCare;
}

static EItemFilterState EvaluateHideIsolateFilter(
	const TViewModelPtr<IOutlinerExtension>& InItem,
	const TOptional<TNotNull<FSequencerTrackFilter_HideIsolate*>> InFilter,
	FRecursiveFilterOverrides& InOverrides,
	const bool bInEvaluateForKeying
	)
{
	// Keying evaluation ignores isolation, but hidden items must remain excluded
	if (bInEvaluateForKeying && InFilter)
	{
		const bool bPasses = InFilter.GetValue()->PassesFilterForKeying(InItem.AsModel());
		return bPasses ? EItemFilterState::Include : EItemFilterState::Exclude;
	}
	return EvaluateFilter(InItem, InFilter, InOverrides);
}

} // namespace FilterEval

FSequencerFilterEvaluation EvaluateSequencerFilterBar(
	const TViewModelPtr<IOutlinerExtension>& InItem, 
	const FSequencerFilterContext& InFilters,
	const FRecursiveFilterOverrides& InOverrides,
	const bool bInEvaluateForKeying
	)
{
	FRecursiveFilterOverrides NewOverrides = InOverrides;
	
	// The below is sorted in the order we expect to evaluate the fastest.
	
	const EItemFilterState HideIsolateFilterResult = FilterEval::EvaluateHideIsolateFilter(InItem, InFilters.HideIsolate, NewOverrides, bInEvaluateForKeying);
	if (!PassesFilterState(HideIsolateFilterResult))
	{
		return FSequencerFilterEvaluation(HideIsolateFilterResult, NewOverrides);
	}
	
	const EItemFilterState TextFilterResult = FilterEval::EvaluateFilter(InItem, InFilters.TextFilter, NewOverrides);
	if (!PassesFilterState(TextFilterResult))
	{
		return FSequencerFilterEvaluation(TextFilterResult, NewOverrides);
	}
	
	const EItemFilterState CustomTextResult = EvaluateConjunctive(InItem, InFilters.CustomTextFilters, NewOverrides);
	if (!PassesFilterState(CustomTextResult))
	{
		return FSequencerFilterEvaluation(CustomTextResult, NewOverrides);
	}
	
	// The internal filters act as a pre-filter... before user filters are applied.
	const EItemFilterState InternalEval = EvaluateConjunctive(InItem, InFilters.InternalFilters, NewOverrides);
	if (!PassesFilterState(InternalEval))
	{
		return FSequencerFilterEvaluation(InternalEval, NewOverrides);
	}
	
	// The filter pills that the user manually checks and unchecks add or remove items... which encodes an OR condition
	const EItemFilterState CommonEval = EvaluateDisjunctive(InItem, InFilters.CommonFilters, NewOverrides);
	if (!PassesFilterState(CommonEval))
	{
		return FSequencerFilterEvaluation(CommonEval, NewOverrides);
	}
	
	// All filter results must pass. Effectively, this will combine to Include or DoNotCare.
	const EItemFilterState CombinedResult = CombineConjunctive(
		TextFilterResult, HideIsolateFilterResult, CommonEval, InternalEval, CustomTextResult
		);
	return FSequencerFilterEvaluation(CombinedResult, NewOverrides);
}
} // namespace UE::Sequencer
