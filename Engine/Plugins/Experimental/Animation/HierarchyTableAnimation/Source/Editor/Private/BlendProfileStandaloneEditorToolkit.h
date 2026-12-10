// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BlendProfileStandalone.h"
#include "Toolkits/AssetEditorToolkit.h"

class SHierarchyTable;
class IHierarchyTable;

class FBlendProfileStandaloneEditorToolkit : public FAssetEditorToolkit
{
public:
	void InitEditor(const TArray<UObject*>& InObjects);

	// Begin FAssetEditorToolkit
	void OnClose() override;

	void RegisterTabSpawners(const TSharedRef<class FTabManager>& TabManager) override;
	void UnregisterTabSpawners(const TSharedRef<class FTabManager>& TabManager) override;

	FName GetToolkitFName() const override { return "BlendProfileEditor"; }
	FText GetBaseToolkitName() const override { return INVTEXT("Blend Profile Editor"); }
	FString GetWorldCentricTabPrefix() const override { return "Blend Profile "; }
	FLinearColor GetWorldCentricTabColorScale() const override { return {}; }
	// End FAssetEditorToolkit

private:
	void OnSkeletonHierarchyChanged();

	void ExtendToolbar();

	TObjectPtr<UBlendProfileStandalone> BlendProfile;

	TSharedPtr<IHierarchyTable> HierarchyTableWidgetInterface;
};
