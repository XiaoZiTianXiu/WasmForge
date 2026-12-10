// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Filters/Filters/NavigationToolFilter_Marks.h"
#include "Filters/NavigationToolFilterCommands.h"
#include "Items/NavigationToolMarker.h"
#include "Items/NavigationToolSequence.h"
#include "MovieScene.h"

#define LOCTEXT_NAMESPACE "NavigationToolFilter_Marks"

namespace UE::SequenceNavigator
{

bool FNavigationToolFilter_Marks::ContainsMarkedFrameMatching(const FNavigationToolViewModelPtr& InItem
	, const TFunctionRef<bool(const FMovieSceneMarkedFrame&)> InPredicate)
{
	if (!InItem)
	{
		return false;
	}

	if (const Sequencer::TViewModelPtr<FNavigationToolMarker> MarkerItem = InItem.ImplicitCast())
	{
		const FMovieSceneMarkedFrame* const MarkedFrame = MarkerItem->GetMarkedFrame();
		return MarkedFrame && InPredicate(*MarkedFrame);
	}

	if (const Sequencer::TViewModelPtr<FNavigationToolSequence> SequenceItem = InItem.ImplicitCast())
	{
		// A sequence's marks live in its own MovieScene, so check the data directly instead of
		// visiting each marker child item
		if (const UMovieScene* const MovieScene = SequenceItem->GetSequenceMovieScene())
		{
			for (const FMovieSceneMarkedFrame& MarkedFrame : MovieScene->GetMarkedFrames())
			{
				if (InPredicate(MarkedFrame))
				{
					return true;
				}
			}
		}
	}

	return false;
}

FNavigationToolFilter_Marks::FNavigationToolFilter_Marks(INavigationToolFilterBar& InFilterInterface, TSharedPtr<FFilterCategory> InCategory)
	: FNavigationToolFilter(InFilterInterface, MoveTemp(InCategory))
{
}

FText FNavigationToolFilter_Marks::GetDefaultToolTipText() const
{
	return LOCTEXT("NavigationToolFilter_MarksToolTip", "Show only single-frame marks and the sequences that contain them");
}

TSharedPtr<FUICommandInfo> FNavigationToolFilter_Marks::GetToggleCommand() const
{
	return FNavigationToolFilterCommands::Get().ToggleFilter_Marks;
}

FText FNavigationToolFilter_Marks::GetDisplayName() const
{
	return LOCTEXT("NavigationToolFilter_Marks", "Marks");
}

FSlateIcon FNavigationToolFilter_Marks::GetIcon() const
{
	return FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("AnimTimeline.SectionMarker"));
}

FString FNavigationToolFilter_Marks::GetName() const
{
	return StaticName();
}

bool FNavigationToolFilter_Marks::PassesFilter(const FNavigationToolViewModelPtr InItem) const
{
	return ContainsMarkedFrameMatching(InItem
		, [](const FMovieSceneMarkedFrame& InMarkedFrame)
		{
			return !InMarkedFrame.IsRange();
		});
}

} // namespace UE::SequenceNavigator

#undef LOCTEXT_NAMESPACE
