// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MarkingMenuSettings.h"

#include "Containers/Array.h"
#include "Customization/MarkingMenuSettingsEdit.h"
#include "UObject/NameTypes.h"
#include "UObject/UObjectBaseUtility.h"
#include "UObject/UnrealType.h"

const FMarkingMenuCustomization* UMarkingMenuUserSettings::FindMenuCustomization(FName InMenuName) const
{
	for (const FMarkingMenuCustomization& Customization : Menus)
	{
		if (Customization.MenuName == InMenuName)
		{
			return &Customization;
		}
	}
	return nullptr;
}

const FMarkingMenuCustomMenu* UMarkingMenuUserSettings::FindCustomMenu(FName InMenuName) const
{
	for (const FMarkingMenuCustomMenu& CustomMenu : CustomMenus)
	{
		if (CustomMenu.MenuName == InMenuName)
		{
			return &CustomMenu;
		}
	}
	return nullptr;
}

const FMarkingMenuTriggerOverride* UMarkingMenuUserSettings::FindTriggerOverride(FName InTriggerName) const
{
	for (const FMarkingMenuTriggerOverride& Override : Triggers)
	{
		if (Override.TriggerName == InTriggerName)
		{
			return &Override;
		}
	}
	return nullptr;
}

FName UMarkingMenuUserSettings::GetContainerName() const
{
	return FName("Editor");
}

FName UMarkingMenuUserSettings::GetCategoryName() const
{
	return FName("Plugins");
}

#if WITH_EDITOR
void UMarkingMenuUserSettings::PostEditChangeProperty(FPropertyChangedEvent& InEvent)
{
	Super::PostEditChangeProperty(InEvent);

	// A slider drag fires this per step; the final ValueSet saves, syncs and broadcasts once.
	if (!HasAnyFlags(RF_ClassDefaultObject) || InEvent.ChangeType == EPropertyChangeType::Interactive)
	{
		return;
	}

	using namespace UE::MarkingMenus::Private;

	SaveAndSyncUserSettings(*this);
	OnUserSettingsChanged().Broadcast();
}
#endif
