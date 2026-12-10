// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ISceneOutlinerTreeItem.h"
#include "OutlinerEntryItem.h"

class UUAFRigVMAsset;

namespace UE::UAF::Editor
{

struct FOutlinerCategoryItem : FOutlinerItem
{
	static const FSceneOutlinerTreeItemType Type;

	struct FItemData
	{
		TWeakObjectPtr<UUAFRigVMAsset> InWeakOwner;
		int32 SortValue;

		FStringView InCategoryName;
		FStringView InParentCategoryName;
		FStringView InCategoryPath;
	};

	FOutlinerCategoryItem(FSceneOutlinerTreeItemType InType, const FItemData& InItemData);

	// Begin ISceneOutlinerTreeItem overrides
	virtual bool CanInteract() const override { return true; }
	virtual TSharedRef<SWidget> GenerateLabelWidget(ISceneOutliner& Outliner, const STableRow<FSceneOutlinerTreeItemPtr>& InRow) override final;
	virtual FString GetDisplayString() const override final;
	virtual FSceneOutlinerTreeItemID GetID() const override;
	// End ISceneOutlinerTreeItem overrides

	FString CategoryName;
	FString ParentCategoryName;
	FString CategoryPath;
};

}
