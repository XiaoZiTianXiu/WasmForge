// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Session/Activity/ActivityColumn.h"

void FActivityColumn::BuildColumnWidget(const TSharedRef<SConcertSessionActivities>& Owner,  const TSharedRef<FConcertSessionActivity>& Activity, SOverlay::FScopedWidgetSlotArguments& Slot) const
{
    if (GenerateColumnWidgetCallback.IsBound())
    {
	    GenerateColumnWidgetCallback.Execute(Owner, Activity, Slot);
    }
}

void FActivityColumn::ExecutePopulateSearchString(const TSharedRef<SConcertSessionActivities>& Owner, const FConcertSessionActivity& Activity, TArray<FString>& ExistingSearchStrings) const
{
	if (PopulateSearchStringCallback.IsBound())
	{
		PopulateSearchStringCallback.Execute(Owner, Activity, ExistingSearchStrings);
	}
}
