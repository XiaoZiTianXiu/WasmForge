// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Columns/AvaOutlinerTagColumn.h"
#include "Columns/Slate/SAvaOutlinerTag.h"
#include "Item/IAvaOutlinerItem.h"

#define LOCTEXT_NAMESPACE "AvaOutlinerTagColumn"

FText FAvaOutlinerTagColumn::GetColumnDisplayNameText() const
{
	return LOCTEXT("TagColumn", "Tags");
}

SHeaderRow::FColumn::FArguments FAvaOutlinerTagColumn::ConstructHeaderRowColumn()
{
	return SHeaderRow::Column(GetColumnId())
		.FillWidth(1.0f)
		.DefaultLabel(GetColumnDisplayNameText());
}

TSharedRef<SWidget> FAvaOutlinerTagColumn::ConstructRowWidget(FAvaOutlinerItemPtr InItem
	, const TSharedRef<FAvaOutlinerView>& InOutlinerView
	, const TSharedRef<SAvaOutlinerTreeRow>& InRow)
{
	return SNew(SAvaOutlinerTag, InItem, InRow);
}

#undef LOCTEXT_NAMESPACE
