// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "FilterGroupEvaluation.h"
#include "Containers/Array.h"
#include "Misc/NotNull.h"

class FSequencerTrackFilter_HideIsolate;
class FSequencerTrackFilter_CustomText;
class FSequencerTrackFilter;
class FSequencerTrackFilter_Text;

namespace UE::Sequencer
{

constexpr SIZE_T NumInlineFilters = 8;
template<typename T>
using TFilterArray = TArray<T, TInlineAllocator<NumInlineFilters>>;

/**
 * The filters run by FSequencerFilterBar. The members are specific to the needs of FSequencerFilterBar. 
 * An item passes if the conjunction of filters passes, i.e. all filters pass on the item.
 */
struct FSequencerFilterContext
{
	/** The search box filter, if active. */
	TOptional<TNotNull<FSequencerTrackFilter_Text*>> TextFilter;
	
	/** The isolate / hide / show filter, if active. */
	TOptional<TNotNull<FSequencerTrackFilter_HideIsolate*>> HideIsolate;
	
	TFilterArray<TNotNull<FSequencerTrackFilter*>> CommonFilters;
	
	TFilterArray<TNotNull<FSequencerTrackFilter*>> InternalFilters;
	
	TFilterArray<TNotNull<FSequencerTrackFilter*>> CustomTextFilters;
	
	/** @return The number of active filters. */
	int32 NumFilters() const
	{
		return static_cast<int32>(TextFilter.IsSet()) 
			+ static_cast<int32>(HideIsolate.IsSet()) 
			+ CommonFilters.Num()
			+ InternalFilters.Num()
			+ CustomTextFilters.Num();
	}
};

/** Result of calling EvaluateSequencerFilterBar. */
struct FSequencerFilterEvaluation
{
	/** Indicates what to do with the item. */
	EItemFilterState ItemResult;
	
	/** The new overrides to apply to children of the item. */
	FRecursiveFilterOverrides NewOverrides;
};

/** Calls FSequencerFilterBase::OnPreFilter on all filters that require it. */
void InvokePreFilter(const FSequencerFilterContext& InFilters);

/**
 * Evaluates the filters of FSequencerFilterBar.
 *
 * @param InItem The item to evaluate the filters on
 * @param InFilters The filters that are active and should be evaluated
 * @param InOverrides Filter results inherited from ancestor items
 * @param bInEvaluateForKeying True to evaluate for keying, where the hide/isolate filter ignores isolation so hidden items stay excluded but isolation cannot exclude anything
 */
FSequencerFilterEvaluation EvaluateSequencerFilterBar(
	const TViewModelPtr<IOutlinerExtension>& InItem,
	const FSequencerFilterContext& InFilters,
	const FRecursiveFilterOverrides& InOverrides,
	const bool bInEvaluateForKeying = false
	);

} // namespace UE::Sequencer
