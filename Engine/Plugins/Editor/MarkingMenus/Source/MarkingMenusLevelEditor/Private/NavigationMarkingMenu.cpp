// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NavigationMarkingMenu.h"

#include "EditorViewportCommands.h"
#include "Framework/Commands/UICommandInfo.h"
#include "MarkingMenusLevelEditorNames.h"
#include "MarkingMenuTypes.h"
#include "Templates/SharedPointer.h"
#include "ToolMenu.h"
#include "ToolMenus.h"
#include "ToolMenuSection.h"
#include "UObject/NameTypes.h"

namespace UE::MarkingMenus::LevelEditor
{
	void RegisterNavigationMarkingMenu()
	{
		UToolMenus* ToolMenus = UToolMenus::Get();

		// UnregisterOwner strips this module's sections but leaves the menu registered, so a restarted module refills it.
		UToolMenu* Menu = ToolMenus->RegisterMenu(NavigationMenuName, NAME_None, EMultiBoxType::Menu, false);
		if (Menu == nullptr)
		{
			return;
		}

		// A section named after a slot places its entry in that direction. The other directions are left to the
		// Animation Marking Menus plugin, which fills them while a Control Rig edit mode is active.
		Menu->AddSection(::LexToString(EMarkingMenuSlot::SE)).AddMenuEntry(FEditorViewportCommands::Get().FocusViewportToSelection);
	}
}
