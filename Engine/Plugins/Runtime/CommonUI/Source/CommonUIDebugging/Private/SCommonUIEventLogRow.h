// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "CommonUIQuery.h"
#include "CommonUIDebuggingTypes.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"

namespace CommonUIEventLogRowHelper
{
	static FLinearColor EventTypeColor(ECommonUIDebuggingEventType Type)
	{
		switch (Type)
		{
		case ECommonUIDebuggingEventType::Activated:              return FLinearColor(0.30f, 0.85f, 0.30f);
		case ECommonUIDebuggingEventType::Deactivated:            return FLinearColor(0.90f, 0.35f, 0.30f);
		case ECommonUIDebuggingEventType::WidgetRebuilt:          return FLinearColor(0.85f, 0.75f, 0.25f);
		case ECommonUIDebuggingEventType::InputModeChanged:       return FLinearColor(0.35f, 0.60f, 1.00f);
		case ECommonUIDebuggingEventType::InputConfigChanged:     return FLinearColor(0.45f, 0.70f, 1.00f);
		case ECommonUIDebuggingEventType::InputMethodChanged:     return FLinearColor(0.90f, 0.55f, 0.15f);
		case ECommonUIDebuggingEventType::DisplayedWidgetChanged: return FLinearColor(0.55f, 0.85f, 0.55f);
		case ECommonUIDebuggingEventType::TransitioningChanged:   return FLinearColor(0.60f, 0.60f, 0.60f);
			// The magenta the tree graph and the runtime overlay already use for focus, so focus reads as
			// one color across all three tools.
		case ECommonUIDebuggingEventType::FocusRedirected:        return FLinearColor(1.00f, 0.37f, 0.85f);
		default:                                                return FLinearColor(0.75f, 0.75f, 0.75f);
		}
	}

	/**
	 * How a logged player reads in the Player column and the filter menu: "Player 2" while they are in the
	 * session, their raw id once they have left.
	 *
	 * Indices compact when someone leaves, so the one a departed player's events were recorded under now
	 * belongs to whoever shifted into the slot; reusing it would present two players' rows as one.
	 */
	static FText DescribePlayer(const FCommonUIPlayerId& PlayerId)
	{
		if (!PlayerId.IsValid())
		{
			return FText::GetEmpty();
		}

		const int32 PlayerIndex = CommonUIQuery::ResolvePlayerIndexForId(PlayerId);
		return PlayerIndex == INDEX_NONE
			? FText::Format(NSLOCTEXT("CommonUIEventLog", "PlayerGone", "{0} (left)"), FText::FromString(PlayerId.ToString()))
			: FText::Format(NSLOCTEXT("CommonUIEventLog", "PlayerN", "Player {0}"), FText::AsNumber(PlayerIndex));
	}

	static FString FormatEntryLine(const FCommonUIEvent& Entry)
	{
		FString Line = FString::Printf(TEXT("seq %lld  %s"), Entry.Seq, CommonUIDebuggingTypes::EventTypeName(Entry.EventType));
		if (!Entry.WidgetName.IsEmpty())
		{
			Line += FString::Printf(TEXT("  %s"), *Entry.WidgetName);
		}
		if (!Entry.Payload.IsEmpty())
		{
			Line += FString::Printf(TEXT("  %s"), *Entry.Payload);
		}
		return Line;
	}
}

namespace CommonUIEventLogCol
{
	const FName Status(TEXT("Status"));
	const FName Seq(TEXT("Seq"));
	const FName Time(TEXT("Time"));
	const FName Type(TEXT("Type"));
	const FName Widget(TEXT("Widget"));
	const FName Payload(TEXT("Payload"));
	const FName Player(TEXT("Player"));
	const FName Frame(TEXT("Frame"));
}

class SCommonUIEventLogRow : public SMultiColumnTableRow<TSharedPtr<FCommonUIEvent>>
{
public:
	SLATE_BEGIN_ARGS(SCommonUIEventLogRow) {}
		SLATE_ARGUMENT(TSharedPtr<FCommonUIEvent>, Entry)
		SLATE_ARGUMENT(double, BaseTimeSeconds)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& Owner)
	{
		Entry = InArgs._Entry;
		BaseTime = InArgs._BaseTimeSeconds;
		SMultiColumnTableRow<TSharedPtr<FCommonUIEvent>>::Construct(
			FSuperRowType::FArguments()
				.ToolTipText(Entry.IsValid() ? FText::FromString(CommonUIEventLogRowHelper::FormatEntryLine(*Entry)) : FText::GetEmpty()),
			Owner);
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& Column) override
	{
		if (!Entry.IsValid())
		{
			return SNullWidget::NullWidget;
		}
		const FCommonUIEvent& Row = *Entry;
		const FLinearColor Color = CommonUIEventLogRowHelper::EventTypeColor(Row.EventType);

		auto TextCell = [](const FString& Text) -> TSharedRef<SWidget>
		{
			return SNew(SBox).Padding(FMargin(4.0f, 1.0f))
				[
					SNew(STextBlock).Text(FText::FromString(Text))
				];
		};

		if (Column == CommonUIEventLogCol::Status)
		{
			return SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(2.0f)
				[
					SNew(SColorBlock).Color(Color).Size(FVector2D(10.0, 10.0))
				];
		}
		if (Column == CommonUIEventLogCol::Seq)
		{
			return TextCell(FString::Printf(TEXT("%lld"), Row.Seq));
		}
		if (Column == CommonUIEventLogCol::Time)
		{
			return TextCell(FString::Printf(TEXT("%.2f"), Row.TimeSeconds - BaseTime));
		}
		if (Column == CommonUIEventLogCol::Type)
		{
			return SNew(SBox).Padding(FMargin(4.0f, 1.0f))
				[
					SNew(STextBlock)
					.Text(FText::FromString(CommonUIDebuggingTypes::EventTypeName(Row.EventType)))
					.ColorAndOpacity(FSlateColor(Color))
				];
		}
		if (Column == CommonUIEventLogCol::Widget)
		{
			return TextCell(Row.WidgetName);
		}
		if (Column == CommonUIEventLogCol::Payload)
		{
			return TextCell(Row.Payload);
		}
		if (Column == CommonUIEventLogCol::Player)
		{
			return TextCell(CommonUIEventLogRowHelper::DescribePlayer(Row.PlayerId).ToString());
		}
		if (Column == CommonUIEventLogCol::Frame)
		{
			return TextCell(FString::Printf(TEXT("%lld"), Row.FrameCounter));
		}
		return SNullWidget::NullWidget;
	}

private:
	TSharedPtr<FCommonUIEvent> Entry;
	double BaseTime = 0.0;
};
