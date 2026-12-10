// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Effector/Menus/CEEditorEffectorMenuOptions.h"

#include "Misc/EnumClassFlags.h"

FCEEditorEffectorMenuOptions::FCEEditorEffectorMenuOptions(const TSet<ECEEditorEffectorMenuType>& InMenus)
{
	for (const ECEEditorEffectorMenuType& Menu : InMenus)
	{
		MenuTypes |= static_cast<uint8>(Menu);
	}
}

FCEEditorEffectorMenuOptions& FCEEditorEffectorMenuOptions::CreateSubMenu(bool bInCreateSubMenu)
{
	bCreateSubMenu = bInCreateSubMenu;
	return *this;
}

FCEEditorEffectorMenuOptions& FCEEditorEffectorMenuOptions::UseTransact(bool bInUseTransact)
{
	bUseTransact = bInUseTransact;
	return *this;
}

bool FCEEditorEffectorMenuOptions::IsMenuType(ECEEditorEffectorMenuType InMenuType) const
{
	return EnumHasAnyFlags(static_cast<ECEEditorEffectorMenuType>(MenuTypes), InMenuType);
}