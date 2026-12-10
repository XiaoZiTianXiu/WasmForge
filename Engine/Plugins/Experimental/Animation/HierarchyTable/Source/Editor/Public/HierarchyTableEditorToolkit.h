// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HierarchyTable.h"
#include "Toolkits/AssetEditorToolkit.h"

class SHierarchyTable;

class FHierarchyTableEditorToolkit : public FAssetEditorToolkit
{
public:
	void InitEditor(const TArray<UObject*>& InObjects);

	// Begin FAssetEditorToolkit
	void RegisterTabSpawners(const TSharedRef<class FTabManager>& TabManager) override;
	void UnregisterTabSpawners(const TSharedRef<class FTabManager>& TabManager) override;

	FName GetToolkitFName() const override { return "HierarchyTableEditor"; }
	FText GetBaseToolkitName() const override { return INVTEXT("Hierarchy Table Editor"); }
	FString GetWorldCentricTabPrefix() const override { return "Hierarchy Table "; }
	FLinearColor GetWorldCentricTabColorScale() const override { return {}; }
	// End FAssetEditorToolkit

	void ExtendToolbar();
private:
	void HandleOnEntryAdded(const int32 EntryIndex);

	TObjectPtr<UHierarchyTable> HierarchyTable;

	TSharedPtr<SHierarchyTable> HierarchyTableWidget;
};
