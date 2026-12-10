// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VirtualScoutingSettings.h"


namespace UE::VirtualScouting::Private
{
	static const FName PluginsCategoryName = TEXT("Plugins");
};


FName UVirtualScoutingSettings::GetCategoryName() const
{
	return UE::VirtualScouting::Private::PluginsCategoryName;
}

UVirtualScoutingSettings* UVirtualScoutingSettings::GetVirtualScoutingSettings()
{
	return GetMutableDefault<UVirtualScoutingSettings>();
}

FName UVirtualScoutingEditorSettings::GetCategoryName() const
{
	return UE::VirtualScouting::Private::PluginsCategoryName;
}

UVirtualScoutingEditorSettings* UVirtualScoutingEditorSettings::GetVirtualScoutingEditorSettings()
{
	return GetMutableDefault<UVirtualScoutingEditorSettings>();
}
