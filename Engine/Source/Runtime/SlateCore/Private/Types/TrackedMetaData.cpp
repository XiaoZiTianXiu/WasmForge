// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Types/TrackedMetaData.h"
#include "Widgets/Accessibility/SlateWidgetTracker.h"

FTrackedMetaData::FTrackedMetaData(const SWidget* InTrackedWidget, TArray<FName>&& InTags)
{
	if (FSlateWidgetTracker::Get().IsEnabled())
	{
		if (ensure(InTrackedWidget != nullptr && InTags.Num() > 0))
		{
			TrackedWidget = InTrackedWidget;
			Tags = MoveTemp(InTags);
			FSlateWidgetTracker::Get().AddTrackedWidget(TrackedWidget, Tags);
		}
	}
}

FTrackedMetaData::FTrackedMetaData(const SWidget* InTrackedWidget, FName InTags)
{
	if (FSlateWidgetTracker::Get().IsEnabled())
	{
		if (ensure(InTrackedWidget != nullptr && !InTags.IsNone()))
		{
			TrackedWidget = InTrackedWidget;
			Tags.Emplace(MoveTemp(InTags));
			FSlateWidgetTracker::Get().AddTrackedWidget(TrackedWidget, Tags);
		}
	}
}

FTrackedMetaData::~FTrackedMetaData()
{
	if (FSlateWidgetTracker::Get().IsEnabled())
	{
		FSlateWidgetTracker::Get().RemoveTrackedWidget(TrackedWidget);
	}
}
