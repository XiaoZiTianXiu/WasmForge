// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OutlinerEntryItem.h"
#include "OutlinerEntryItemWidget.h"
#include "Widgets/Views/SListView.h"
#include "ISceneOutliner.h"

namespace UE::UAF::Editor
{

const FSceneOutlinerTreeItemType FOutlinerEntryItem::Type(&FOutlinerItem::Type);
FOutlinerEntryItem::FOutlinerEntryItem(FSceneOutlinerTreeItemType InType, const FItemData& InItemData) : FOutlinerItem(InType, InItemData) {}

TSharedRef<SWidget> FOutlinerEntryItem::GenerateLabelWidget(ISceneOutliner& Outliner, const STableRow<FSceneOutlinerTreeItemPtr>& InRow)
{
	TSharedRef<SOutlinerEntryLabel> LabelWidget = SNew(SOutlinerEntryLabel, *this, Outliner, InRow);
	RenameRequestEvent.BindSP(LabelWidget->TextBlock.Get(), &SInlineEditableTextBlock::EnterEditingMode);
	return LabelWidget;
}
}
