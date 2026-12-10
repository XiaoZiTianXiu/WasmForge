// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ISceneOutlinerTreeItem.h"
#include "Common/Outliner/OutlinerEntryItem.h"
#include "Variables/UAFVariableScope.h"

class UUAFSharedVariablesEntry;
class UAnimNextVariableEntry;

namespace UE::UAF::Editor
{

struct FVariablesOutlinerEntryItem : FOutlinerEntryItem
{
	static const FSceneOutlinerTreeItemType Type;
	
	struct FItemData 
	{
		UAnimNextVariableEntry* Entry;
		const FProperty* Property;
		int32 SortValue;
	};

	FVariablesOutlinerEntryItem() = delete;
	FVariablesOutlinerEntryItem(const FVariablesOutlinerEntryItem::FItemData& InItemData);

	// Begin ISceneOutlinerTreeItem overrides
	virtual bool IsValid() const override;
	virtual FSceneOutlinerTreeItemID GetID() const override;
	virtual FString GetDisplayString() const override;
	virtual bool CanInteract() const override { return true; }
	virtual FString GetPackageName() const override;
	virtual TSharedRef<SWidget> GenerateLabelWidget(ISceneOutliner& Outliner, const STableRow<FSceneOutlinerTreeItemPtr>& InRow) override;
	// End ISceneOutlinerTreeItem overrides

	// Renames the item to the specified name
	virtual void Rename(const FText& InNewName) const override;

	// Validates the new item name
	virtual bool ValidateName(const FText& InNewName, FText& OutErrorMessage) const override;

	virtual FStringView GetCategoryPath() const override;
	virtual bool IsReadOnly() const override;
	virtual FName GetEntryName() const override;
	virtual FGuid GetEntryGuid() const override;

	// Scope (Input/Internal/Local) accessors backing the variables scope column.
	EUAFVariableScope GetVariableScope() const;
	void SetVariableScope(EUAFVariableScope InScope) const;

	// Scopes the owning asset class permits declaring. Empty if the owning asset
	// cannot be resolved.
	TConstArrayView<EUAFVariableScope> GetAllowedScopes() const;

	// Reason some scopes are disabled in the picker, empty when all can be chosen
	FText GetScopeRestrictionTooltip() const;

	// True if the scope may be changed on this item (editable, and more than one choice)
	bool CanSetVariableScope() const;

	bool HasStructOwner() const { return bStructOwner; }

	// Ptr to the underlying entry if this variable came from an asset
	TWeakObjectPtr<UAnimNextVariableEntry> WeakEntry;

	// The data interface entry this entry is from, if any
	TWeakObjectPtr<const UUAFSharedVariablesEntry> WeakSharedVariablesEntry;

	// Ptr to the property if this variable came from a struct
	TFieldPath<const FProperty> PropertyPath;

	bool bStructOwner = false;
};

}
