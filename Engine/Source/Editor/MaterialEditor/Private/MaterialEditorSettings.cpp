// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialEditorSettings.h"

#include "Framework/Docking/LayoutExtender.h"
#include "MaterialEditorTabs.h"

void UMaterialEditorSettings::SetOnGetExternalAssetTabSpawners(FOnGetExternalTabsForAsset InOnGetExternalTabsForAsset, FOnExternalExtendLayoutForAsset InOnExternalExtendLayoutForAsset)
{
	OnGetExternalTabsForAsset = InOnGetExternalTabsForAsset;
	OnExternalExtendLayoutForAsset = InOnExternalExtendLayoutForAsset;
}

void UMaterialEditorSettings::GetExternalTabSpawnersForAsset(TSharedRef<FAssetEditorToolkit> InHostToolkit, UObject& InAsset, TArray<TSharedRef<FWorkflowTabFactory>>& OutExternalTabSpawners) const
{
	OnGetExternalTabsForAsset.ExecuteIfBound(InHostToolkit, InAsset, OutExternalTabSpawners);
}

void UMaterialEditorSettings::ExternalExtendLayoutForAsset(TSharedRef<FLayoutExtender> InLayoutExtender, UObject& InAsset) const
{
	OnExternalExtendLayoutForAsset.ExecuteIfBound(InLayoutExtender, InAsset);
}

FName UMaterialEditorSettings::GetNodesOverviewTabId() const
{
	return FMaterialEditorTabs::MaterialOverviewTabId;
}

FName UMaterialEditorSettings::GetPaletteTabId() const
{
	return FMaterialEditorTabs::PaletteTabId;
}