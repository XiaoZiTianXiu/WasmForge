// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace UE::MarkingMenus::LevelEditor
{
	/**
	 * Registers the NavigationMenuName menu (shown to users as Animation) with Frame Selected in SE. Other plugins add
	 * the animation entries; the entry is named after FocusViewportToSelection so a plugin can replace it by name.
	 * Call from a UToolMenus startup callback, inside an FToolMenuOwnerScoped for OwnerName.
	 */
	void RegisterNavigationMarkingMenu();
}
