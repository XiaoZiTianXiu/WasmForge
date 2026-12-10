// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ISceneOutlinerHierarchy.h"
#include "Common/Outliner/OutlinerHierarchy.h"

class UUAFRigVMAssetEditorData;
class UUAFRigVMAsset;

namespace UE::UAF::Editor
{

class FVariablesOutlinerHierarchy : public FOutlinerHierarchy
{
public:
	FVariablesOutlinerHierarchy(ISceneOutlinerMode* Mode);
	FVariablesOutlinerHierarchy(const FVariablesOutlinerHierarchy&) = delete;
	FVariablesOutlinerHierarchy& operator=(const FVariablesOutlinerHierarchy&) = delete;

	// Begin ISceneOutlinerHierarchy overrides
	virtual FSceneOutlinerTreeItemPtr FindOrCreateParentItem(const ISceneOutlinerTreeItem& Item, const TMap<FSceneOutlinerTreeItemID, FSceneOutlinerTreeItemPtr>& Items, bool bCreate = false) override;
	// End ISceneOutlinerHierarchy overrides

	virtual void CreateItemsForAsset(const UUAFRigVMAssetEditorData* EditorData, TArray<FSceneOutlinerTreeItemPtr>& OutItems) const override;
};

}