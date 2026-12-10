// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Filters/Filters/NavigationToolFilter_MarkRanges.h"
#include "Filters/Filters/NavigationToolFilter_Marks.h"
#include "Filters/NavigationToolFilterCommands.h"
#include "MovieScene.h"
#include "NavigationToolStyle.h"

#define LOCTEXT_NAMESPACE "NavigationToolFilter_MarkRanges"

namespace UE::SequenceNavigator
{

FNavigationToolFilter_MarkRanges::FNavigationToolFilter_MarkRanges(INavigationToolFilterBar& InFilterInterface, TSharedPtr<FFilterCategory> InCategory)
	: FNavigationToolFilter(InFilterInterface, MoveTemp(InCategory))
{
}

FText FNavigationToolFilter_MarkRanges::GetDefaultToolTipText() const
{
	return LOCTEXT("NavigationToolFilter_MarkRangesToolTip", "Show only mark ranges and the sequences that contain them");
}

TSharedPtr<FUICommandInfo> FNavigationToolFilter_MarkRanges::GetToggleCommand() const
{
	return FNavigationToolFilterCommands::Get().ToggleFilter_MarkRanges;
}

FText FNavigationToolFilter_MarkRanges::GetDisplayName() const
{
	return LOCTEXT("NavigationToolFilter_MarkRanges", "Mark Ranges");
}

FSlateIcon FNavigationToolFilter_MarkRanges::GetIcon() const
{
	return FSlateIcon(FNavigationToolStyle::Get().GetStyleSetName(), TEXT("Item.MarkerRange.Icon"));
}

FString FNavigationToolFilter_MarkRanges::GetName() const
{
	return StaticName();
}

bool FNavigationToolFilter_MarkRanges::PassesFilter(const FNavigationToolViewModelPtr InItem) const
{
	return FNavigationToolFilter_Marks::ContainsMarkedFrameMatching(InItem
		, [](const FMovieSceneMarkedFrame& InMarkedFrame)
		{
			return InMarkedFrame.IsRange();
		});
}

} // namespace UE::SequenceNavigator

#undef LOCTEXT_NAMESPACE
