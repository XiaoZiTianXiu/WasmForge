// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NavigationToolDefines.h"
#include "Menus/NavigationToolItemContextMenu.h"
#include "Menus/NavigationToolToolbarMenu.h"

namespace UE::SequenceNavigator
{

FName GetToolBarMenuName()
{
	return FNavigationToolToolbarMenu::GetMenuName();
}

FName GetItemContextMenuName()
{
	return FNavigationToolItemContextMenu::GetMenuName();
}

} // namespace UE::SequenceNavigator
