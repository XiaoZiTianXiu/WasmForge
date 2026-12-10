// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "OutlinerItem.h"

namespace UE::UAF::Editor
{

struct FOutlinerEntryItem : FOutlinerItem
{
	static const FSceneOutlinerTreeItemType Type;

	FOutlinerEntryItem(FSceneOutlinerTreeItemType InType, const FItemData& InItemData);
	virtual ~FOutlinerEntryItem() override {}

	virtual TSharedRef<SWidget> GenerateLabelWidget(ISceneOutliner& Outliner, const STableRow<FSceneOutlinerTreeItemPtr>& InRow) override;

	virtual FName GetEntryName() const { return NAME_None; }
	virtual FGuid GetEntryGuid() const { return FGuid(); }
	virtual bool IsReadOnly() const = 0;
	virtual FStringView GetCategoryPath() const = 0;
	virtual void GetItemIconAndColor(const FSlateBrush*& OutIcon, FSlateColor& OutColor) const {}
};

}


