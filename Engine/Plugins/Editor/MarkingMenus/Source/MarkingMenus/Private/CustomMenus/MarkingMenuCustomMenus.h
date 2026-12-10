// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "MarkingMenuTypes.h"
#include "ToolMenuOwner.h"
#include "UObject/NameTypes.h"

class IMarkingMenusModule;
class UMarkingMenuUserSettings;
struct FMarkingMenuCustomMenu;

/** Keeps the menus and triggers of the user's custom marking menus in step with the settings. */
namespace UE::MarkingMenus::Private::CustomMenus
{
	/** Owner of every custom menu trigger, so a sync can replace them all. */
	inline const FLazyName OwnerName(TEXT("MarkingMenus.CustomMenus"));

	/** A key-only trigger with no command: its input exists only as a user override. */
	FMarkingMenuTrigger MakeCustomMenuTrigger(const FMarkingMenuCustomMenu& InCustomMenu);

	/**
	 * Replaces every trigger of InOwner with one per custom menu in InSettings, in array order, and registers each
	 * menu's ToolMenus menu. A menu stays registered once it exists, so a deleted custom menu leaves an empty
	 * registered menu behind; its trigger is gone, so nothing opens it.
	 */
	void SyncCustomMenus(const UMarkingMenuUserSettings& InSettings, IMarkingMenusModule& InModule, FToolMenuOwner InOwner);
}
