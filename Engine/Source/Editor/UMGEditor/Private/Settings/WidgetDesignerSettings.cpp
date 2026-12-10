// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Settings/WidgetDesignerSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WidgetDesignerSettings)

UWidgetDesignerSettings::UWidgetDesignerSettings()
{

	Favorites = CreateDefaultSubobject<UWidgetPaletteFavorites>(TEXT("WidgetPaletteFavorites"));

	CategoryName = TEXT("ContentEditors");

	GridSnapEnabled = true;
	GridSnapSize = 4;
	bShowOutlines = true;
	bExecutePreConstructEvent = true;
	bRespectLocks = true;
	CreateOnCompile = EDisplayOnCompile::DoC_ErrorsOrWarnings;
	DismissOnCompile = EDisplayOnCompile::DoC_ErrorsOrWarnings;
	DefaultPreviewResolution = FUintVector2(1280, 720);
}

#if WITH_EDITOR

FText UWidgetDesignerSettings::GetSectionText() const
{
	return NSLOCTEXT("UMG", "WidgetDesignerSettingsName", "Widget Designer");
}

FText UWidgetDesignerSettings::GetSectionDescription() const
{
	return NSLOCTEXT("UMG", "WidgetDesignerSettingsDescription", "Configure options for the Widget Designer.");
}

#endif
