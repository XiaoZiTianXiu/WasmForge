// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldBookmark/Browser/FolderTableRow.h"
#include "WorldBookmark/Browser/Icons.h"

#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/SInlineEditableTextBlock.h"
#include "Widgets/Text/STextBlock.h"

namespace UE::WorldBookmark::Browser
{

void FFolderTableRow::Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTableView, FFolderTreeItemRef InItem)
{
	WeakTreeItem = InItem;
	STableRow::Construct(
		STableRow::FArguments(InArgs)
		.OnDragDetected(this, &FWorldBookmarkTableRowBase::OnRowDragDetected)
		.OnCanAcceptDrop(this, &FWorldBookmarkTableRowBase::OnRowCanAcceptDrop)
		.OnAcceptDrop(this, &FWorldBookmarkTableRowBase::OnRowAcceptDrop),
		InOwnerTableView);

	ChildSlot
	[
		CreateTreeLabelWidget(SharedThis(this))
	];
}

}
