// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Common/Outliner/OutlinerAccessSpecifierItem.h"

class UUAFRigVMAsset;
class URigVMCollapseNode;
class URigVMLibraryNode;

namespace UE::UAF::Editor
{
struct FFunctionsOutlinerCollapsedGraphItem : FOutlinerAccessSpecifierItem
{
	static const FSceneOutlinerTreeItemType Type;
	
	struct FItemData
	{
		const TWeakObjectPtr<UUAFRigVMAsset>& Asset;
		const int32 SortValue;
		URigVMCollapseNode* CollapseNode;
		URigVMLibraryNode* OwningNode;
	};
	
	FFunctionsOutlinerCollapsedGraphItem() = delete;
	FFunctionsOutlinerCollapsedGraphItem(const FItemData& ItemData);
	
	// Begin ISceneOutlinerTreeItem overrides
	virtual bool IsValid() const override;
	virtual FSceneOutlinerTreeItemID GetID() const override;
	virtual FString GetDisplayString() const override;
	virtual bool CanInteract() const override { return true; }
	virtual FString GetPackageName() const override;
	// End ISceneOutlinerTreeItem overrides
	
	virtual bool IsReadOnly() const override;
	virtual void SetExportScope(const EUAFVariableScope& InScope) const override {}
	virtual EUAFVariableScope GetExportScope() const override;
	virtual bool CanSetExportScope() const override;
	virtual FStringView GetCategoryPath() const override;
	virtual void GetItemIconAndColor(const FSlateBrush*& OutBrush, FSlateColor& OutColor) const override;
	virtual void Rename(const FText& InNewName) const override;
	virtual bool ValidateName(const FText& InNewName, FText& OutErrorMessage) const override;

	TWeakObjectPtr<URigVMCollapseNode> WeakCollapseNode;
	TWeakObjectPtr<URigVMLibraryNode> WeakOwningNode;
};
}
