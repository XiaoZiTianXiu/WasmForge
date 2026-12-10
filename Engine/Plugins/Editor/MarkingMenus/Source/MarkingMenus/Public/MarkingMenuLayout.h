// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/StaticArray.h"
#include "CoreTypes.h"
#include "Framework/Commands/UIAction.h"
#include "Internationalization/Text.h"
#include "MarkingMenuTypes.h"
#include "Misc/Optional.h"
#include "Textures/SlateIcon.h"
#include "UObject/NameTypes.h"

class UToolMenu;
struct FMarkingMenuCustomization;
struct FToolMenuContext;
struct FToolMenuEntry;

/** A ToolMenus entry resolved for display in a marking menu. */
struct FMarkingMenuItem
{
	/** Name of the source FToolMenuEntry. */
	FName EntryName;

	FText Label;
	FSlateIcon Icon;

	/** Resolved against the generated menu's context; ExecuteAction is bound unless bIsSubMenu. A submenu item never binds ExecuteAction; its CanExecuteAction is the entry's own, so the author can grey it (unbound means always enabled). A Marking Menu entry without a target binds only a CanExecuteAction that returns false. */
	FUIAction Action;

	/** A submenu item is opened by crossing the submenu radius toward its slot and is never selected. A Marking Menu entry without a target is one: it draws disabled and never opens. */
	bool bIsSubMenu = false;

	/**
	 * The menu this item opens by name: for a Marking Menu user entry, or for a ToolMenus submenu entry with a target
	 * registered through IMarkingMenusModule::RegisterSubMenuTarget. None for other submenu entries, which open
	 * through GenerateSubMenu.
	 */
	FName SubMenuName;

	/** Action.CanExecute(). Disabled items still occupy their slot so the layout does not shift with editor state. */
	MARKINGMENUS_API bool IsEnabled() const;

	/** Action.GetCheckState() == Checked, re-evaluated on every call so toggles show the live editor state. */
	MARKINGMENUS_API bool IsChecked() const;
};

/** The eight compass slots of a marking menu plus the entries that did not get one. */
struct FMarkingMenuLayout
{
	/** Indexed by static_cast<int32>(EMarkingMenuSlot). */
	TStaticArray<TOptional<FMarkingMenuItem>, MarkingMenuRadialSlotCount> Slots;

	/** Entries without a radial slot, in menu order. */
	TArray<FMarkingMenuItem> Overflow;

	/** Item in a radial slot, or nullptr when the slot is empty or InSlot is Overflow. */
	MARKINGMENUS_API const FMarkingMenuItem* GetSlotItem(EMarkingMenuSlot InSlot) const;

	/** True when there are no slot items and no overflow items. */
	MARKINGMENUS_API bool IsEmpty() const;
};

namespace UE::MarkingMenus
{
	/**
	 * Lays out a menu returned by UToolMenus::GenerateMenu.
	 *
	 * Only visible menu entries are used: submenu entries, and others with a bound action. Disabled entries are kept.
	 * A submenu entry takes a slot like any other and its item has bIsSubMenu set; when the entry has a registered
	 * submenu target, the item's SubMenuName is that target.
	 * If any section is named N..NW, an entry in such a section takes that slot when it is free, and every other
	 * entry goes to Overflow. Otherwise entries fill N, E, S, W, NE, SE, SW, NW in order and the rest go to Overflow;
	 * entries in a section named Overflow always go straight to Overflow and never take a radial slot.
	 * A section named Overflow alone does not switch the menu out of auto layout.
	 * An entry whose name repeats an earlier entry's name goes to Overflow with a warning.
	 */
	MARKINGMENUS_API FMarkingMenuLayout ResolveLayout(const UToolMenu& InGeneratedMenu);

		/**
	 * As above, then applies the user's customization. An override moves or hides the first entry of that name,
	 * and user entries are added as items; neither is added to the menu's sections, so they never change the choice
	 * between direction and auto layout. Pinned items are placed first (overridden entries in menu order, then user
	 * entries in array order); one whose slot is taken, or that names Overflow, goes to Overflow. Unpinned entries
	 * then follow the rules above, with auto layout skipping taken slots.
	 * A menu with no usable registered entry stays empty, so customization cannot open a menu that is closed on purpose.
	 *
	 * @param InCustomization May be null for no customization.
	 */
	MARKINGMENUS_API FMarkingMenuLayout ResolveLayout(const UToolMenu& InGeneratedMenu, const FMarkingMenuCustomization* InCustomization);

	/**
	 * As above, but for a user's custom menu (bInIsCustomMenu) the "no usable registered entry stays empty" rule is
	 * skipped: a custom menu has no registered entries of its own, so its user entries alone make it non-empty.
	 */
	MARKINGMENUS_API FMarkingMenuLayout ResolveLayout(const UToolMenu& InGeneratedMenu, const FMarkingMenuCustomization* InCustomization, bool bInIsCustomMenu);

	/** Command entries resolve through the context's command lists; others through UToolMenus::ConvertUIAction. Unbound when neither applies. */
	MARKINGMENUS_API FUIAction ResolveEntryAction(const FToolMenuEntry& InEntry, const FToolMenuContext& InContext);
}
