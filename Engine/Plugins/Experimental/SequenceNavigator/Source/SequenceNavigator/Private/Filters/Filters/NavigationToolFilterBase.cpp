// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Filters/Filters/NavigationToolFilterBase.h"
#include "Filters/INavigationToolFilterBar.h"
#include "Filters/ISequencerFilterBar.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NavigationToolFilterBase)

namespace UE::SequenceNavigator
{

using namespace Sequencer;

FNavigationToolFilter::FNavigationToolFilter(INavigationToolFilterBar& InOutFilterInterface, TSharedPtr<FFilterCategory>&& InCategory)
	: FSequencerFilterBase<FNavigationToolViewModelPtr>(InOutFilterInterface, MoveTemp(InCategory))
{
}

INavigationToolFilterBar& FNavigationToolFilter::GetFilterInterface() const
{
	return static_cast<INavigationToolFilterBar&>(FilterInterface);
}

} // namespace UE::SequenceNavigator
