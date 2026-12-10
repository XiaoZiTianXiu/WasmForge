// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "XRCreativeSettings.h"


namespace UE::XRCreative::Private
{
	static const FName PluginsCategoryName = TEXT("Plugins");
};


FName UXRCreativeSettings::GetCategoryName() const
{
	return UE::XRCreative::Private::PluginsCategoryName;
}

UXRCreativeSettings* UXRCreativeSettings::GetXRCreativeSettings()
{
	return GetMutableDefault<UXRCreativeSettings>();
}

FName UXRCreativeEditorSettings::GetCategoryName() const
{
	return UE::XRCreative::Private::PluginsCategoryName;
}

UXRCreativeEditorSettings* UXRCreativeEditorSettings::GetXRCreativeEditorSettings()
{
	return GetMutableDefault<UXRCreativeEditorSettings>();
}
