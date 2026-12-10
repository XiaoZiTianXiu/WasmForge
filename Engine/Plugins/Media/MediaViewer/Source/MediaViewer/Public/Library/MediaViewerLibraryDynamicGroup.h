// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Library/MediaViewerLibraryGroup.h"

#include "Delegates/Delegate.h"
#include "Misc/Optional.h"

namespace UE::MediaViewer
{

class IMediaViewerLibrary;

/**
 * Contains all data for a Library group which has dynamic elements based on an external source.
 */
struct FMediaViewerLibraryDynamicGroup : public FMediaViewerLibraryGroup
{
	DECLARE_DELEGATE_RetVal(TArray<TSharedRef<FMediaViewerLibraryItem>>, FGenerateItems)

	MEDIAVIEWER_API FMediaViewerLibraryDynamicGroup(const TSharedRef<IMediaViewerLibrary>& InLibrary, const FText& InName,
		const FText& InToolTip, FGenerateItems InItemGenerator);

	MEDIAVIEWER_API FMediaViewerLibraryDynamicGroup(const TSharedRef<IMediaViewerLibrary>& InLibrary, const FGuid& InId,
		const FText& InName, const FText& InToolTip, FGenerateItems InItemGenerator);

	virtual ~FMediaViewerLibraryDynamicGroup() override = default;

	/** Regenerates the items, reporting a change only where the result differs from what the group held. */
	MEDIAVIEWER_API virtual void UpdateItems();

	MEDIAVIEWER_API FSimpleMulticastDelegate::RegistrationType& GetOnItemsUpdated();

protected:
	TWeakPtr<IMediaViewerLibrary> LibraryWeak;
	FGenerateItems GenerateItemsDelegate;
	FSimpleMulticastDelegate OnItemsUpdated;

	/** Values whose id could not be claimed, so that each is reported once rather than on every poll. */
	TSet<FString> UnclaimedStringValues;

	/**
	 * Builds the new item id list, adding newly generated items to the library.
	 *
	 * @param OutRemovedIds Ids this group held for items no longer generated. Releasing them is the
	 *        caller's job, and only once this group has stopped referencing them, or CanRemoveItem refuses.
	 *        An id another group still shows has to be left alone, RemoveItem taking an item out of every
	 *        group.
	 * @return Unset when there is nothing to do, which leaves OutRemovedIds empty.
	 */
	TOptional<TArray<FGuid>> GetUpdatedIds(const TArray<FGuid>& InCurrentIds, TArray<FGuid>& OutRemovedIds);
};

} // UE::MediaViewer
