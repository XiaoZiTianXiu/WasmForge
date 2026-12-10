// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ISceneOutlinerTreeItem.h"
#include "Common/Outliner/OutlinerCategoryItem.h"

class UUAFRigVMAsset;

namespace UE::UAF::Editor
{

struct FFunctionsOutlinerCategoryItem : FOutlinerCategoryItem
{
	static const FSceneOutlinerTreeItemType Type;

	FFunctionsOutlinerCategoryItem(const FOutlinerCategoryItem::FItemData& InItemData);
	
	virtual void Rename(const FText& InNewName) const override final;
	virtual bool ValidateName(const FText& InNewName, FText& OutErrorMessage) const override final;
};

}
