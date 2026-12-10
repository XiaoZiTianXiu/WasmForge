// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Delegates/Delegate.h"

class FEditorModeTools;
struct FToolMenuContext;
struct FToolMenuSection;

namespace UE::MarkingMenus::LevelEditor
{
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnPopulateLevelViewportMenuContext, FToolMenuContext& /*OutContext*/);

	/**
	 * Broadcast each time the context of a level viewport marking menu is filled, including the customization panel's
	 * preview, after the viewport's own command lists. A module whose commands work in the viewport without being in
	 * those lists (Sequencer's, for example) appends its command list here so menu and user entries can resolve them.
	 */
	MARKINGMENUSLEVELEDITOR_API FOnPopulateLevelViewportMenuContext& OnPopulateLevelViewportMenuContext();

	DECLARE_DELEGATE_RetVal_OneParam(bool, FOnAddCamerasSequenceEntry, FToolMenuSection& /*InSection*/);

	/**
	 * Asked each time the Cameras menu is built, for its SW slot. A module that can offer a sequence entry there binds
	 * it, adds its entry to the section and returns true. When it is unbound or returns false, SW is the Bookmarks
	 * submenu.
	 */
	MARKINGMENUSLEVELEDITOR_API FOnAddCamerasSequenceEntry& OnAddCamerasSequenceEntry();

	/**
	 * Appends the toolkit command list of every active mode to the context, so commands a mode binds (Control Rig's
	 * Zero Transforms, for example) resolve in user entries and menu entries of the level viewport menus.
	 * Modes without a toolkit are skipped.
	 */
	MARKINGMENUSLEVELEDITOR_API void AppendModeCommandLists(const FEditorModeTools& InModeTools, FToolMenuContext& OutContext);
}
