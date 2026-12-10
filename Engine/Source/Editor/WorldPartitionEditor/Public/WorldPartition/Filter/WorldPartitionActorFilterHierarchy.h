// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ISceneOutlinerHierarchy.h"

class FWorldPartitionActorFilterMode;

class FWorldPartitionActorFilterHierarchy : public ISceneOutlinerHierarchy
{
public:
	static TUniquePtr<FWorldPartitionActorFilterHierarchy> Create(FWorldPartitionActorFilterMode* Mode);

	virtual ~FWorldPartitionActorFilterHierarchy();

	//~ Begin ISceneOutlinerHierarchy interface
	virtual void CreateItems(TArray<FSceneOutlinerTreeItemPtr>& OutItems) const override;
	virtual void CreateChildren(const FSceneOutlinerTreeItemPtr& Item, TArray<FSceneOutlinerTreeItemPtr>& OutItems) const override;
	virtual FSceneOutlinerTreeItemPtr FindOrCreateParentItem(const ISceneOutlinerTreeItem& Item, const TMap<FSceneOutlinerTreeItemID, FSceneOutlinerTreeItemPtr>& Items, bool bCreate = false) override;
	//~ End ISceneOutlinerHierarchy interface

private:
	virtual void CreateChildren(const FSceneOutlinerTreeItemPtr& Item, TArray<FSceneOutlinerTreeItemPtr>& OutItems, bool bRecursive) const;
	FWorldPartitionActorFilterHierarchy(FWorldPartitionActorFilterMode* Mode);
};