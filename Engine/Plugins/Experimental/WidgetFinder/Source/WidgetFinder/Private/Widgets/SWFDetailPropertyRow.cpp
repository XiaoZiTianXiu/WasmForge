// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SWFDetailPropertyRow.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Internationalization/Internationalization.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateColor.h"
#include "Styling/SlateTypes.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/WFWidgetHelpers.h"

#define LOCTEXT_NAMESPACE "SWFDetailPropertyRow"

namespace UE::WidgetFinder::Private::Widgets
{
	void SDetailPropertyRow::Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& OwnerTable)
	{
		Row = InArgs._Row;
		SMultiColumnTableRow<FDetailRowPtr>::Construct(FSuperRowType::FArguments(), OwnerTable);
	}

	TSharedRef<SWidget> SDetailPropertyRow::GenerateWidgetForColumn(const FName& ColumnName)
	{
		if (ColumnName == Actions)
		{
			return SNew(SBox)
				.Padding(FMargin(2.0f, 0.0f))
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				[
					SNew(SButton)
					.ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("SimpleButton"))
					.ToolTip(MakeIgnoredToolTip(LOCTEXT("CopyValueTooltip", "Copy this value to the clipboard.")))
					.OnClicked(this, &SDetailPropertyRow::HandleCopyClicked)
					[
						SNew(SImage)
						.Image(FCoreStyle::Get().GetBrush("GenericCommands.Copy"))
						.ColorAndOpacity(FSlateColor::UseForeground())
					]
				];
		}

		FText CellText;
		if (Row.IsValid())
		{
			if (ColumnName == Category)
			{
				CellText = FText::FromString(Row->Category);
			}
			else if (ColumnName == Property)
			{
				CellText = FText::FromString(Row->Key);
			}
			else
			{
				CellText = FText::FromString(Row->Value);
			}
		}

		// Editable text rather than a text block with a tooltip. It reads the same, painting no background
		// and, read-only, showing no caret, while letting the value be selected and copied and opening no
		// popup, which a value cell that already shows its text has no use for. A tooltip is cheap either way:
		// MakeIgnoredToolTip keeps its content out of the store, and Slate reuses one host window per owner.
		const FTextBlockStyle& NormalText = FCoreStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText");

		// Single-line on purpose: auto-wrapping measures against the previous frame's width, leaving the row
		// heights, and so the scrollbar, stale until something else dirties the layout.
		return SNew(SBox)
			.Padding(FMargin(6.0f, 2.0f))
			.VAlign(VAlign_Center)
			[
				SNew(SEditableText)
				.Text(CellText)
				.IsReadOnly(true)
				.AllowContextMenu(false)
				.Font(NormalText.Font)
				.ColorAndOpacity(NormalText.ColorAndOpacity)
			];
	}

	FReply SDetailPropertyRow::HandleCopyClicked()
	{
		if (Row.IsValid())
		{
			FPlatformApplicationMisc::ClipboardCopy(*Row->Value);
		}
		return FReply::Handled();
	}
}

#undef LOCTEXT_NAMESPACE
