// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/Views/SHeaderRow.h"

namespace UE::SandboxedEditing
{
struct FFileStateItem;

/** Args for making a column widget in a row. */
struct FMakeFileStateColumnWidgetArgs
{
	/** The row data for this column widget */
	TSharedPtr<FFileStateItem> RowData;
	
	/** The (search) text to highlight in widgets. */
	TAttribute<FText> HighlightText;

	explicit FMakeFileStateColumnWidgetArgs(TSharedPtr<FFileStateItem> InRowData, TAttribute<FText> InHighlightText)
		: RowData(MoveTemp(InRowData))
		, HighlightText(MoveTemp(InHighlightText))
	{}
};

/** Interface for creating Slate widgets for a column. */
class IFileStateColumnWidgetFactory
{
public:
	
	/** @return Info required to construct the column. */
	virtual SHeaderRow::FColumn::FArguments MakeColumnArguments() = 0;
	
	/** @return Widget that should be put into the row for this column */
	virtual TSharedRef<SWidget> MakeColumnWidget(const FMakeFileStateColumnWidgetArgs& InArgs) = 0;

	virtual ~IFileStateColumnWidgetFactory() = default;
};
}
