// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ContentBrowserAssetDataSourceCommands.h"

#define LOCTEXT_NAMESPACE "ContentBrowserAssetDataSourceCommands"

FContentBrowserAssetDataSourceCommands::FContentBrowserAssetDataSourceCommands()
	: TCommands<FContentBrowserAssetDataSourceCommands>(
		TEXT("ContentBrowserAssetDataSource"),
		LOCTEXT("ContentBrowserAssetDataSource", "Content Browser Asset Data Source"),
		NAME_None,
		FAppStyle::GetAppStyleSetName())
{
}

void FContentBrowserAssetDataSourceCommands::RegisterCommands()
{
	UI_COMMAND(
		CaptureThumbnail,
		"Capture Thumbnail",
		"Captures a custom thumbnail from the active viewport for the selected asset(s)",
		EUserInterfaceActionType::Button,
		FInputChord(EKeys::T, EModifierKey::Control | EModifierKey::Shift)
	);
}

#undef LOCTEXT_NAMESPACE
