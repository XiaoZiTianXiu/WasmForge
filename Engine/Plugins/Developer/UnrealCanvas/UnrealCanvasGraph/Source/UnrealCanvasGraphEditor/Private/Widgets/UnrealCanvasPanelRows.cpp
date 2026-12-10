// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/UnrealCanvasPanelRows.h"

#include "Styling/AppStyle.h"
#include "Types/ISlateMetaData.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace UnrealCanvasPanelRows
{
	TSharedRef<SWidget> LabelValue(
		const FText& Label,
		TAttribute<FText> Value,
		const FName Tag,
		const TOptional<FSlateColor>& ValueColor,
		const FText& ToolTip,
		float LabelWidth)
	{
		TSharedRef<STextBlock> ValueText = SNew(STextBlock)
			.Text(MoveTemp(Value))
			.AutoWrapText(true)
			.ToolTipText(ToolTip);

		if (ValueColor.IsSet())
		{
			ValueText->SetColorAndOpacity(ValueColor.GetValue());
		}

		return LabelWidget(Label, ValueText, Tag, ToolTip, LabelWidth);
	}

	TSharedRef<SWidget> LabelWidget(
		const FText& Label,
		TSharedRef<SWidget> Value,
		const FName Tag,
		const FText& ToolTip,
		float LabelWidth)
	{
		// The tag goes on the value, not on the row: a query for UnrealCanvas.Details.Kind should answer
		// "imageGenerator", not hand back a container whose text the caller then has to dig out.
		if (!Tag.IsNone())
		{
			Value->AddMetadata(MakeShared<FTagMetaData>(Tag));
		}

		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.f, 0.f, 8.f, 0.f)
			[
				SNew(SBox)
				.WidthOverride(LabelWidth)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(Label)
					.ToolTipText(ToolTip)
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			[
				Value
			];
	}

	TSharedRef<SWidget> SectionHeader(const FText& Title, const FName Tag)
	{
		TSharedRef<STextBlock> TitleText = SNew(STextBlock)
			.Text(Title)
			.TextStyle(FAppStyle::Get(), "DetailsView.CategoryTextStyle");

		if (!Tag.IsNone())
		{
			TitleText->AddMetadata(MakeShared<FTagMetaData>(Tag));
		}

		return SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.f, 10.f, 0.f, 2.f)
			[
				TitleText
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.f, 0.f, 0.f, 4.f)
			[
				SNew(SSeparator)
				.Thickness(1.f)
			];
	}
}
