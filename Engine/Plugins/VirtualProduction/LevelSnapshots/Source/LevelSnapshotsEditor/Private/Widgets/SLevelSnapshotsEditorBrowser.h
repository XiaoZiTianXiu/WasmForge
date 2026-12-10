// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ContentBrowserDelegates.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class ULevelSnapshotsEditorData;

struct FAssetData;
struct FAssetViewCustomColumn;

class SLevelSnapshotsEditorBrowser : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SLevelSnapshotsEditorBrowser)
	{}

	/** Attribute for retrieving the current context */
	SLATE_ATTRIBUTE(FSoftObjectPath, OwningWorldPath)

	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, ULevelSnapshotsEditorData* InEditorData);
	virtual ~SLevelSnapshotsEditorBrowser() override;

	void SelectAsset(const FAssetData& InAssetData) const;

private:
	
	TArray<FAssetViewCustomColumn> GetCustomColumns() const;
	void OnAssetDoubleClicked(const FAssetData& InAssetData) const;
	bool OnShouldFilterAsset(const FAssetData& InAssetData) const;
	TSharedPtr<SWidget> OnGetAssetContextMenu(const TArray<FAssetData>& SelectedAssets);
	TSharedRef<SToolTip> CreateCustomTooltip(FAssetData& AssetData);
	
	TAttribute<FSoftObjectPath> OwningWorldPathAttribute;

	TWeakObjectPtr<ULevelSnapshotsEditorData> EditorData;
};
