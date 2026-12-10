// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveLinkSettingsCustomization.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "LiveLinkSettings.h"

TSharedRef<IDetailCustomization> FLiveLinkSettingsCustomization::MakeInstance()
{
	return MakeShared<FLiveLinkSettingsCustomization>();
}

void FLiveLinkSettingsCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	// These properties aren't needed when accessed through Live Link Hub.
	DetailBuilder.HideProperty(GET_MEMBER_NAME_CHECKED(ULiveLinkSettings, DefaultLiveLinkPreset));
}
