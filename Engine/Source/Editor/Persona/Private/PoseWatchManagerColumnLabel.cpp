// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PoseWatchManagerColumnLabel.h"
#include "PoseWatchManagerFwd.h"
#include "PoseWatchManagerStandaloneTypes.h"
#include "IPoseWatchManagerTreeItem.h"
#include "IPoseWatchManager.h"

#define LOCTEXT_NAMESPACE "PoseWatchManagerColumnLabel"

SHeaderRow::FColumn::FArguments FPoseWatchManagerItemLabelColumn::ConstructHeaderRowColumn()
{
	return SHeaderRow::Column(GetColumnID())
		.FillWidth(5.0f);
}
const TSharedRef<SWidget> FPoseWatchManagerItemLabelColumn::ConstructRowWidget(FPoseWatchManagerTreeItemRef TreeItem, const STableRow<FPoseWatchManagerTreeItemPtr>& Row)
{
	IPoseWatchManager* PoseWatchManager = WeakPoseWatchManager.Pin().Get();
	check(PoseWatchManager);
	return TreeItem->GenerateLabelWidget(*PoseWatchManager, Row);
}

void FPoseWatchManagerItemLabelColumn::PopulateSearchStrings(const IPoseWatchManagerTreeItem& Item, TArray< FString >& OutSearchStrings) const
{
	OutSearchStrings.Add(Item.GetDisplayString());
}

#undef LOCTEXT_NAMESPACE
