// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Internationalization/Text.h"
#include "Layout/Margin.h"
#include "Math/Vector2D.h"
#include "Styling/SlateColor.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "Debugging/WidgetLifetimeLogTypes.h"
#include "Debugging/WidgetLifetimeLogUI.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"

class SWidgetLifetimeLogRow : public SMultiColumnTableRow<TSharedPtr<FUMGWidgetLifetimeEvent>>
{
public:
	SLATE_BEGIN_ARGS(SWidgetLifetimeLogRow) {}
		SLATE_ARGUMENT(TSharedPtr<FUMGWidgetLifetimeEvent>, Entry)
		SLATE_ARGUMENT(double, BaseTimeSeconds)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& Owner)
	{
		Entry = InArgs._Entry;
		BaseTime = InArgs._BaseTimeSeconds;
		SMultiColumnTableRow<TSharedPtr<FUMGWidgetLifetimeEvent>>::Construct(
			FSuperRowType::FArguments()
				.ToolTipText(Entry.IsValid() ? FText::FromString(UE::UMGEditor::WidgetLifetimeLogUI::FormatEntryLine(*Entry)) : FText::GetEmpty()),
			Owner);
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& Column) override
	{
		using namespace UE::UMGEditor;

		if (!Entry.IsValid())
		{
			return SNullWidget::NullWidget;
		}
		const FUMGWidgetLifetimeEvent& Row = *Entry;
		const FLinearColor Color = WidgetLifetimeLogUI::EventTypeColor(Row.EventType);

		auto TextCell = [](const FString& Text) -> TSharedRef<SWidget>
		{
			return SNew(SBox).Padding(FMargin(4.0f, 1.0f))
				[
					SNew(STextBlock).Text(FText::FromString(Text))
				];
		};

		if (Column == WidgetLifetimeLogCol::Status)
		{
			return SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(2.0f)
				[
					SNew(SColorBlock).Color(Color).Size(FVector2D(10.0, 10.0))
				];
		}
		if (Column == WidgetLifetimeLogCol::Seq)
		{
			return TextCell(FString::Printf(TEXT("%lld"), Row.Seq));
		}
		if (Column == WidgetLifetimeLogCol::Time)
		{
			return TextCell(FString::Printf(TEXT("%.2f"), Row.TimeSeconds - BaseTime));
		}
		if (Column == WidgetLifetimeLogCol::Type)
		{
			return SNew(SBox).Padding(FMargin(4.0f, 1.0f))
				[
					SNew(STextBlock)
					.Text(FText::FromString(WidgetLifetimeLogUI::EventTypeName(Row.EventType)))
					.ColorAndOpacity(FSlateColor(Color))
				];
		}
		if (Column == WidgetLifetimeLogCol::Player)
		{
			return TextCell(WidgetLifetimeLogUI::DescribePlayer(Row));
		}
		if (Column == WidgetLifetimeLogCol::Widget)
		{
			return TextCell(Row.WidgetName);
		}
		if (Column == WidgetLifetimeLogCol::Detail)
		{
			return TextCell(Row.Detail);
		}
		if (Column == WidgetLifetimeLogCol::Class)
		{
			return TextCell(Row.ClassName);
		}
		if (Column == WidgetLifetimeLogCol::Path)
		{
			return TextCell(Row.PathName);
		}
		if (Column == WidgetLifetimeLogCol::Frame)
		{
			return TextCell(FString::Printf(TEXT("%lld"), Row.FrameCounter));
		}
		if (Column == WidgetLifetimeLogCol::ObjectId)
		{
			return TextCell(Row.ObjectId);
		}
		return SNullWidget::NullWidget;
	}

private:
	TSharedPtr<FUMGWidgetLifetimeEvent> Entry;
	double BaseTime = 0.0;
};
