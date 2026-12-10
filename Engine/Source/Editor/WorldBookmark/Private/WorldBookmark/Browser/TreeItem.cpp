// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldBookmark/Browser/TreeItem.h"

namespace UE::WorldBookmark::Browser
{

ITreeItem::ITreeItem(ETreeItemType InType)
	: TreeItemType(InType)
	, ParentItem(nullptr)
{
}

ITreeItem::~ITreeItem()
{
}

ITreeItem* ITreeItem::GetParent() const
{
	return ParentItem;
}

void ITreeItem::SetParent(ITreeItem* InParent)
{
	ParentItem = InParent;
}

FString ITreeItem::GetAssetPath() const
{
	TStringBuilder<256> FullPathBuilder;

	const ITreeItem* CurrentItem = this;
	do
	{
		if (!CurrentItem->GetAssetName().IsNone())
		{
			FullPathBuilder.Prepend(CurrentItem->GetAssetName().ToString());
			FullPathBuilder.Prepend(TEXT("/"));
		}
	} while (CurrentItem = CurrentItem->GetParent(), CurrentItem);

	return FString(FullPathBuilder);
}

}
