// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Layout/SBox.h"
#include "NavLogTypes.h"
#include "NavLogUI.h"

namespace NavLogCol
{
	const FName Seq(TEXT("Seq"));
	const FName Time(TEXT("Time"));
	const FName Type(TEXT("Type"));
	const FName Cause(TEXT("Cause"));
	const FName Key(TEXT("Key"));
	const FName User(TEXT("User"));
	const FName Target(TEXT("Target"));
	const FName Frame(TEXT("Frame"));
	const FName From(TEXT("From"));
	const FName Context(TEXT("Context"));
}

class SNavLogRow : public SMultiColumnTableRow<TSharedPtr<FNavLogTimelineEntry>>
{
public:
	SLATE_BEGIN_ARGS(SNavLogRow) {}
		SLATE_ARGUMENT(TSharedPtr<FNavLogTimelineEntry>, Entry)
		SLATE_ARGUMENT(double, BaseTimeSeconds)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& Owner)
	{
		Entry = InArgs._Entry;
		BaseTime = InArgs._BaseTimeSeconds;
		SMultiColumnTableRow<TSharedPtr<FNavLogTimelineEntry>>::Construct(
			FSuperRowType::FArguments()
				.ToolTipText(Entry.IsValid() ? FText::FromString(NavLogUI::FormatEntryLine(*Entry)) : FText::GetEmpty()),
			Owner);
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& Col) override
	{
		if (!Entry.IsValid()) { return SNullWidget::NullWidget; }
		const FNavLogTimelineEntry& E = *Entry;
		const FLinearColor Color = NavLogUI::EventTypeColor(E.EventType);

		auto TextCell = [](const FString& S) -> TSharedRef<SWidget>
		{
			return SNew(SBox).Padding(FMargin(4, 1))
				[ SNew(STextBlock).Text(FText::FromString(S)).OverflowPolicy(ETextOverflowPolicy::Ellipsis) ];
		};

		if (Col == NavLogCol::Seq)   { return TextCell(FString::Printf(TEXT("%lld"), E.Seq)); }
		if (Col == NavLogCol::Time)  { return TextCell(FString::Printf(TEXT("%.2f"), E.TimeSeconds - BaseTime)); }
		if (Col == NavLogCol::Type)
		{
			return SNew(SBox).Padding(FMargin(4, 1))
				[ SNew(STextBlock).Text(FText::FromString(NavLogTypes::EventTypeName(E.EventType))).ColorAndOpacity(FSlateColor(Color)).OverflowPolicy(ETextOverflowPolicy::Ellipsis) ];
		}
		if (Col == NavLogCol::Cause)  { return TextCell(!E.FocusCause.IsEmpty() ? E.FocusCause : E.NavDirection); }
		if (Col == NavLogCol::Key)    { return TextCell(E.KeyName == TEXT("None") ? FString() : E.KeyName); }
		if (Col == NavLogCol::User)   { return TextCell(E.UserIndex >= 0 ? FString::FromInt(E.UserIndex) : FString()); }
		if (Col == NavLogCol::Target) { return TextCell(E.ToLeaf); }
		if (Col == NavLogCol::Frame)  { return TextCell(FString::Printf(TEXT("%lld"), E.FrameCounter)); }
		if (Col == NavLogCol::From)   { return TextCell(E.FromLeaf); }
		if (Col == NavLogCol::Context) { return TextCell(E.bHasContext ? TEXT("yes") : FString()); }
		return SNullWidget::NullWidget;
	}

private:
	TSharedPtr<FNavLogTimelineEntry> Entry;
	double BaseTime = 0.0;
};
