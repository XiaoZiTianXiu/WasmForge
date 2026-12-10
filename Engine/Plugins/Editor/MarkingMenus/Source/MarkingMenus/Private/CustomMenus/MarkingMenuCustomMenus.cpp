// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CustomMenus/MarkingMenuCustomMenus.h"

#include "Containers/Array.h"
#include "Framework/MultiBox/MultiBoxDefs.h"
#include "IMarkingMenusModule.h"
#include "InputCoreTypes.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuSettings.h"
#include "ToolMenus.h"

namespace UE::MarkingMenus::Private::CustomMenus
{
	FMarkingMenuTrigger MakeCustomMenuTrigger(const FMarkingMenuCustomMenu& InCustomMenu)
	{
		FMarkingMenuTrigger Trigger;
		Trigger.Name = InCustomMenu.MenuName;
		Trigger.MenuName = InCustomMenu.MenuName;
		Trigger.ProviderName = InCustomMenu.ProviderName;
		Trigger.MouseButton = EKeys::Invalid;
		Trigger.TapBehavior = EMarkingMenuTapBehavior::PassThrough;
		Trigger.DisplayName = InCustomMenu.DisplayName;
		return Trigger;
	}

	void SyncCustomMenus(const UMarkingMenuUserSettings& InSettings, IMarkingMenusModule& InModule, FToolMenuOwner InOwner)
	{
		InModule.UnregisterOwner(InOwner);

		UToolMenus* ToolMenus = UToolMenus::TryGet();
		for (const FMarkingMenuCustomMenu& CustomMenu : InSettings.CustomMenus)
		{
			if (ToolMenus != nullptr && !ToolMenus->IsMenuRegistered(CustomMenu.MenuName))
			{
				ToolMenus->RegisterMenu(CustomMenu.MenuName, NAME_None, EMultiBoxType::Menu, false);
			}

			InModule.RegisterTrigger(MakeCustomMenuTrigger(CustomMenu), InOwner);
		}
	}
}
