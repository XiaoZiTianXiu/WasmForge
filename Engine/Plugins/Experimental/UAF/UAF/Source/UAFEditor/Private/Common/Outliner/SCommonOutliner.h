// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ContentBrowserDelegates.h"
#include "SSceneOutliner.h"
#include "WorkspaceAssetRegistryInfo.h"

enum class EAnimNextEditorDataNotifType : uint8;
class UUAFRigVMAsset;
struct FWorkspaceOutlinerItemExport;
class SPositiveActionButton;
class UUAFRigVMAssetEditorData;

namespace UE::Workspace
{
class IWorkspaceEditor;
struct FWorkspaceDocument;
}

namespace UE::UAF::Editor
{

struct FOutlinerEntryItem;

DECLARE_DELEGATE_OneParam(FAssetEditorDataDelegate, UUAFRigVMAssetEditorData*)

using FEntrySelectionFilter = TFunction<bool(const FOutlinerEntryItem&)>;

class SCommonOutliner : public SSceneOutliner
{
	friend class FCommonOutlinerMode;
public:

	SLATE_BEGIN_ARGS(SCommonOutliner) {}
		SLATE_EVENT(FAssetEditorDataDelegate, BindAssetDelegate)
		SLATE_EVENT(FAssetEditorDataDelegate, UnbindAssetDelegate)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const FSceneOutlinerInitializationOptions& InitOptions);
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	void SetExport(const FWorkspaceOutlinerItemExport& InExport);
	TConstArrayView<TSoftObjectPtr<UUAFRigVMAsset>> GetAssetsView() const { return Assets; }	
	void UpdateAssets();
	bool HasAssets() const;

	void RequestSelectEntry(FEntrySelectionFilter InFilter);
	
protected:
	void SetAssets(TConstArrayView<TSoftObjectPtr<UUAFRigVMAsset>> InAssets);
	void HandleAssetLoaded(const FSoftObjectPath& InSoftObjectPath, UUAFRigVMAsset* InAsset);
	void SetHighlightedItem(FSceneOutlinerTreeItemPtr Item) const;
	void ClearHighlightedItem(FSceneOutlinerTreeItemPtr Item) const;
	void RegisterAssetDelegates(const UUAFRigVMAsset* InAsset);
	void UnregisterAssetDelegates(const UUAFRigVMAsset* InAsset);
	void TrySelectPendingEntry();

	TArray<TSoftObjectPtr<UUAFRigVMAsset>> Assets;
	FWorkspaceOutlinerItemExport Export;

	FAssetEditorDataDelegate BindAssetDelegate;
	FAssetEditorDataDelegate UnbindAssetDelegate;

	TOptional<FEntrySelectionFilter> PendingSelectFilter;
	int32 PendingSelectAttempts = 0;
};
}
