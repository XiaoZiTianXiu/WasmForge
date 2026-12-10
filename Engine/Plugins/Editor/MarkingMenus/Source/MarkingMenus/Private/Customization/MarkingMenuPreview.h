// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/StaticArray.h"
#include "CoreTypes.h"
#include "Internationalization/Text.h"
#include "MarkingMenuLayout.h"
#include "MarkingMenuTypes.h"
#include "Misc/Optional.h"
#include "UObject/NameTypes.h"

class UToolMenu;
struct FMarkingMenuCustomization;

namespace UE::MarkingMenus::Private
{
	/** Where a previewed item comes from. */
	enum class EMarkingMenuPreviewSource : uint8
	{
		/** In the slot the menu registered it in. */
		Registered,

		/** A registered entry the user pinned to a slot. */
		Moved,

		/** An entry the user added. */
		User
	};

	struct FMarkingMenuPreviewItem
	{
		FMarkingMenuItem Item;
		EMarkingMenuPreviewSource Source = EMarkingMenuPreviewSource::Registered;
	};

	struct FMarkingMenuPreviewEntry
	{
		FName EntryName;
		FText Label;
	};

	/** What the customization panel draws for one menu. */
	struct FMarkingMenuPreview
	{
		/** Indexed by static_cast<int32>(EMarkingMenuSlot). */
		TStaticArray<TOptional<FMarkingMenuPreviewItem>, MarkingMenuRadialSlotCount> Slots;

		TArray<FMarkingMenuPreviewItem> Overflow;

		/** Hidden overrides in customization order. Stale ones (no such entry now) stay listed, labeled by name, so they can be restored. */
		TArray<FMarkingMenuPreviewEntry> HiddenEntries;

		/**
		 * Every named entry of the uncustomized layout: N..NW in slot order, then Overflow. Unnamed entries still show in
		 * Slots and Overflow but are left out, since changes are stored by entry name.
		 */
		TArray<FMarkingMenuPreviewEntry> RegisteredEntries;

		/** True when there is nothing to draw: no slot items, no overflow and no hidden entries. */
		bool IsEmpty() const;
	};

	/**
	 * Builds the preview of InGeneratedMenu with InCustomization applied, which may be null.
	 * bInIsCustomMenu lets a menu with no registered entries show its user entries, as it does at runtime.
	 */
	FMarkingMenuPreview BuildMarkingMenuPreview(const UToolMenu& InGeneratedMenu, const FMarkingMenuCustomization* InCustomization, bool bInIsCustomMenu = false);

	/**
	 * Generates InTrigger's menu against its provider's preview context, so it holds what it would hold if it opened over
	 * the provider's widget now. Null when the provider is not registered or has nothing to preview against.
	 * The result is an unrooted transient object; use it within the current call.
	 */
	UToolMenu* GeneratePreviewMenu(const FMarkingMenuTrigger& InTrigger);
}
