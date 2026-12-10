// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SWFRow.h"
#include "Internationalization/Text.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/WFWidgetHelpers.h"

namespace UE::WidgetFinder::Private::Widgets
{
	void SRow::Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& OwnerTable)
	{
		Record = InArgs._Record;
		SMultiColumnTableRow<FRecordPtr>::Construct(FSuperRowType::FArguments(), OwnerTable);
	}

	TSharedRef<SWidget> SRow::GenerateWidgetForColumn(const FName& ColumnName)
	{
		if (!Record.IsValid())
		{
			return SNullWidget::NullWidget;
		}

		FText CellText;

		if (ColumnName == StableId)
		{
			CellText = FText::FromString(Record->StableId.ToString());
		}
		else if (ColumnName == Type)
		{
			CellText = FText::FromString(Record->Type);
		}
		else if (ColumnName == Path)
		{
			CellText = FText::FromString(Record->Path);
		}

		// The full value on hover, a long selector path being clipped by its column.
		// Tagged, since a tooltip opens in its own window and there is a cell under the cursor on every row.
		return SNew(SBox)
			.Padding(FMargin(4.0f, 2.0f))
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(CellText)
				.ToolTip(MakeIgnoredToolTip(CellText))
			];
	}
}
