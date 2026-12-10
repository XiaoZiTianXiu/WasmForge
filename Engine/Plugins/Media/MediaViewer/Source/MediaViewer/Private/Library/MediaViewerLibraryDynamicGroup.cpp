// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Library/MediaViewerLibraryDynamicGroup.h"

#include "Library/MediaViewerLibrary.h"
#include "Library/MediaViewerLibraryGroup.h"
#include "Library/MediaViewerLibraryItem.h"
#include "MediaViewer.h"

#define LOCTEXT_NAMESPACE "MediaViewerLibraryDynamicGroup"

namespace UE::MediaViewer
{

namespace
{
	/** True while any group still shows this item, such as History keeping one the user opened. */
	bool IsItemInAnyGroup(const TSharedRef<IMediaViewerLibrary>& InLibrary, const FGuid& InItemId)
	{
		for (const TSharedRef<const FMediaViewerLibraryGroup>& Group : InLibrary->GetGroups())
		{
			if (Group->ContainsItem(InItemId))
			{
				return true;
			}
		}

		return false;
	}

	/** True while any dynamic group holds this item, the group asking included. */
	bool IsItemInAnyDynamicGroup(const TSharedRef<IMediaViewerLibrary>& InLibrary, const FGuid& InItemId)
	{
		for (const TSharedRef<const FMediaViewerLibraryGroup>& Group : InLibrary->GetGroups())
		{
			if (Group->IsDynamic() && Group->ContainsItem(InItemId))
			{
				return true;
			}
		}

		return false;
	}
}

FMediaViewerLibraryDynamicGroup::FMediaViewerLibraryDynamicGroup(const TSharedRef<IMediaViewerLibrary>& InLibrary, const FText& InName,
	const FText& InToolTip, FGenerateItems InItemGenerator)
	: FMediaViewerLibraryDynamicGroup(InLibrary, FGuid::NewGuid(), InName, InToolTip, InItemGenerator)
{
}

FMediaViewerLibraryDynamicGroup::FMediaViewerLibraryDynamicGroup(const TSharedRef<IMediaViewerLibrary>& InLibrary, const FGuid& InId,
	const FText& InName, const FText& InToolTip, FGenerateItems InItemGenerator)
	: FMediaViewerLibraryGroup(InId, InName, InToolTip, /* Dynamic */ true)
	, LibraryWeak(InLibrary)
	, GenerateItemsDelegate(InItemGenerator)
{
	check(GenerateItemsDelegate.IsBound());
}

void FMediaViewerLibraryDynamicGroup::UpdateItems()
{
	TArray<FGuid> RemovedIds;
	TOptional<TArray<FGuid>> NewItems = GetUpdatedIds(Items, RemovedIds);

	if (!NewItems.IsSet())
	{
		return;
	}

	Items = MoveTemp(NewItems.GetValue());

	// The library refuses to remove an item that a dynamic group still references, so this has to
	// happen after Items has been updated. @see FMediaViewerLibrary::CanRemoveItem
	if (TSharedPtr<IMediaViewerLibrary> Library = LibraryWeak.Pin())
	{
		const TSharedRef<IMediaViewerLibrary> LibraryRef = Library.ToSharedRef();

		for (const FGuid& RemovedId : RemovedIds)
		{
			// RemoveItem takes the item out of every group, so releasing one History still shows would
			// delete the user's entry for a viewport they opened.
			if (!IsItemInAnyGroup(LibraryRef, RemovedId))
			{
				Library->RemoveItem(RemovedId);
			}
		}
	}

	OnItemsUpdated.Broadcast();
}

FSimpleMulticastDelegate::RegistrationType& FMediaViewerLibraryDynamicGroup::GetOnItemsUpdated()
{
	return OnItemsUpdated;
}

TOptional<TArray<FGuid>> FMediaViewerLibraryDynamicGroup::GetUpdatedIds(const TArray<FGuid>& InCurrentIds,
	TArray<FGuid>& OutRemovedIds)
{
	OutRemovedIds.Reset();

	TSharedPtr<IMediaViewerLibrary> Library = LibraryWeak.Pin();

	if (!Library.IsValid())
	{
		return {};
	}

	TMap<FString, FGuid> ExistingItems;

	for (const FGuid& CurrentId : InCurrentIds)
	{
		if (TSharedPtr<FMediaViewerLibraryItem> CurrentItem = Library->GetItem(CurrentId))
		{
			ExistingItems.Add(CurrentItem->GetStringValue(), CurrentItem->GetId());
		}
	}

	const TArray<TSharedRef<FMediaViewerLibraryItem>> UpdatedItems = GenerateItemsDelegate.Execute();

	// Keep the order the generator produced them in so the list doesn't reshuffle between updates.
	TArray<FGuid> UpdatedIds;
	UpdatedIds.Reserve(UpdatedItems.Num());

	TSet<FString> StringValues;
	StringValues.Reserve(UpdatedItems.Num());

	// Rebuilt rather than amended, so a value that comes back still failing is reported afresh.
	TSet<FString> StillUnclaimed;

	for (const TSharedRef<FMediaViewerLibraryItem>& UpdatedItem : UpdatedItems)
	{
		const FString StringValue = UpdatedItem->GetStringValue();

		// Recorded as soon as the value is seen, so that every way out of this iteration counts as having
		// handled it rather than letting the next item carrying it repeat the lookup.
		bool bValueAlreadySeen = false;
		StringValues.Add(StringValue, &bValueAlreadySeen);

		if (bValueAlreadySeen)
		{
			continue;
		}

		const FGuid* ExistingId = ExistingItems.Find(StringValue);

		// Another group may already hold an item for this value, History keeping the ones the user opened.
		// Reuse it, so that its entry and this one stay the same item.
		TSharedPtr<FMediaViewerLibraryItem> RetainedItem;

		if (!ExistingId)
		{
			RetainedItem = Library->FindItemByValue(UpdatedItem->GetItemType(), StringValue);

			// A dynamic group generates its own items rather than retaining this group's, and
			// FindItemByValue searches the whole library - the media track and media texture groups both
			// produce items for a UMediaTexture either can reach, and would otherwise share one. The
			// asking group cannot be the match: a value it still shows was found in ExistingItems above.
			if (RetainedItem.IsValid() && IsItemInAnyDynamicGroup(Library.ToSharedRef(), RetainedItem->GetId()))
			{
				RetainedItem.Reset();
			}
		}

		FGuid ItemId = UpdatedItem->GetId();

		if (ExistingId)
		{
			ItemId = *ExistingId;
		}
		else if (RetainedItem.IsValid())
		{
			ItemId = RetainedItem->GetId();
		}

		if (UpdatedIds.Contains(ItemId))
		{
			continue;
		}

		if (ExistingId)
		{
			ExistingItems.Remove(StringValue);
		}
		else if (!RetainedItem.IsValid() && !Library->AddItem(UpdatedItem))
		{
			// The id is registered against a different value and nothing releases it on this group's
			// behalf, so say so rather than dropping the entry silently - once, not on every poll.
			StillUnclaimed.Add(StringValue);

			if (!UnclaimedStringValues.Contains(StringValue))
			{
				UE_LOGF(LogMediaViewer, Warning,
					"Dynamic group '%ls' could not claim id %ls for '%ls'. The entry has been left out.",
					*Name.ToString(), *ItemId.ToString(), *StringValue);
			}

			continue;
		}

		UpdatedIds.Add(ItemId);
	}

	UnclaimedStringValues = MoveTemp(StillUnclaimed);

	// A spurious change makes the library widget request another refresh, which regenerates these items
	// again on the next tick. Nothing is reported as removed on this path.
	if (UpdatedIds == InCurrentIds)
	{
		return {};
	}

	ExistingItems.GenerateValueArray(OutRemovedIds);

	return MoveTemp(UpdatedIds);
}

} // UE::MediaViewer

#undef LOCTEXT_NAMESPACE
