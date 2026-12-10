// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ISceneOutlinerTreeItem.h"
#include "Common/Outliner/OutlinerAccessSpecifierItem.h"

class URigVMLibraryNode;
class UUAFSharedVariablesEntry;

namespace UE::UAF::Editor
{

struct FFunctionsOutlinerEntryItem : FOutlinerAccessSpecifierItem
{
	static const FSceneOutlinerTreeItemType Type;
	
	struct FItemData
	{
		const TWeakObjectPtr<UUAFRigVMAsset>& Asset;
		const int32 SortValue;
		URigVMLibraryNode* LibraryNode;
	};

	FFunctionsOutlinerEntryItem() = delete;
	FFunctionsOutlinerEntryItem(const FItemData& ItemData);

	// Begin ISceneOutlinerTreeItem overrides
	virtual bool IsValid() const override;
	virtual FSceneOutlinerTreeItemID GetID() const override;
	virtual FString GetDisplayString() const override;
	virtual bool CanInteract() const override { return true; }
	virtual FString GetPackageName() const override;
	// End ISceneOutlinerTreeItem overrides

	// Renames the item to the specified name
	virtual void Rename(const FText& InNewName) const override;

	// Validates the new item name
	virtual bool ValidateName(const FText& InNewName, FText& OutErrorMessage) const override;

	virtual FStringView GetCategoryPath() const override;

	virtual void SetExportScope(const EUAFVariableScope& InScope) const override;
	virtual EUAFVariableScope GetExportScope() const override;
	virtual bool CanSetExportScope() const override;
	virtual bool IsReadOnly() const override;
	virtual void GetItemIconAndColor(const FSlateBrush*& OutBrush, FSlateColor& OutColor) const override;
	virtual FName GetEntryName() const override;
	virtual FGuid GetEntryGuid() const override;

	// Ptr to the underlying RigVM library node representing this function within the RigVMAsset
	TWeakObjectPtr<URigVMLibraryNode> WeakLibraryNode;

	// The data interface entry this entry is from, if any
	TWeakObjectPtr<const UUAFSharedVariablesEntry> WeakSharedVariablesEntry;
};

}
