// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace UE::MarkingMenus::LevelEditor
{
	/**
	 * Registers the CamerasMenuName menu: Perspective in NW, the orthographic views in the other directions except SW,
	 * and one Overflow entry per camera actor in the viewport's world, sorted by label and built each time the menu
	 * opens. Picking a camera looks through it. SW is a dynamic block built each time the menu opens: it holds the entry
	 * the OnAddCamerasSequenceEntry() hook adds when a module binds it and returns true, otherwise the Bookmarks submenu.
	 * Call from a UToolMenus startup callback, inside an FToolMenuOwnerScoped for OwnerName.
	 */
	void RegisterCamerasMarkingMenu();
}
