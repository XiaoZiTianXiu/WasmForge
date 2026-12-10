// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SMultiSelectQuestion.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Styling/StyleColors.h"
#include "SurveyTextSanitizer.h"
#include "SurveyWidgetStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SMultiSelectQuestion"

namespace UE::Survey::SMultiSelectQuestionHelpers::Private
{
	// Rounded toggle-pill geometry, shared by every option brush below.
	constexpr float OptionRadius = 4.0f;
	constexpr float OptionOutlineWidth = 1.0f;
}

TSharedRef<SSurveyQuestion> SMultiSelectQuestion::Create(const TSharedRef<FSurveyQuestion>& InQuestion)
{
	TSharedRef<FMultiSelectQuestion> Typed = StaticCastSharedRef<FMultiSelectQuestion>(InQuestion);
	return SNew(SMultiSelectQuestion).Question(Typed);
}

void SMultiSelectQuestion::SetInitialAnswer(const FSurveyQuestionAnswer& Answer)
{
	// The option toggles read SelectedIds via bound IsChecked lambdas, so restoring it re-checks them
	// on the next paint; restore the free text too if this question has the field.
	SelectedIds = Answer.SelectedOptionIds;
	if (FreeTextBox.IsValid() && !Answer.CommentText.IsEmpty())
	{
		FreeTextBox->SetText(FText::FromString(Answer.CommentText));
	}
}

void SMultiSelectQuestion::Construct(const FArguments& InArgs)
{
	using namespace UE::Survey::SMultiSelectQuestionHelpers::Private;

	Question = InArgs._Question;
	check(Question.IsValid());

	// Rounded toggle pills with a thin black outline. Per-state fills give a lighter hover (like the
	// Skip/Next buttons), and the checkbox handles the toggle + hover transitions natively.
	auto BoxBrush = [](const FSlateColor& Fill) { return FSlateRoundedBoxBrush(Fill, OptionRadius, FStyleColors::Black, OptionOutlineWidth); };
	OptionToggleStyle = FCheckBoxStyle();
	OptionToggleStyle.SetCheckBoxType(ESlateCheckBoxType::ToggleButton);
	OptionToggleStyle.SetUncheckedImage(BoxBrush(FStyleColors::Secondary));
	OptionToggleStyle.SetUncheckedHoveredImage(BoxBrush(FStyleColors::Hover));
	OptionToggleStyle.SetUncheckedPressedImage(BoxBrush(FStyleColors::Header));
	OptionToggleStyle.SetCheckedImage(BoxBrush(FStyleColors::Primary));
	OptionToggleStyle.SetCheckedHoveredImage(BoxBrush(FStyleColors::PrimaryHover));
	OptionToggleStyle.SetCheckedPressedImage(BoxBrush(FStyleColors::PrimaryPress));
	OptionToggleStyle.SetPadding(FMargin(10.0f, 6.0f));

	// Up to 3 options stack in a single column; 4+ use two equal columns that fill the panel width,
	// filled row by row (left-to-right, top-to-bottom). An odd lone option fills its whole row.
	TSharedRef<SVerticalBox> OptionGrid = SNew(SVerticalBox);
	const int32 NumOptions = Question->Options.Num();
	const int32 NumColumns = (NumOptions <= 3) ? 1 : 2;
	for (int32 RowStart = 0; RowStart < NumOptions; RowStart += NumColumns)
	{
		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		for (int32 Column = 0; Column < NumColumns; ++Column)
		{
			const int32 OptionIndex = RowStart + Column;
			if (OptionIndex >= NumOptions)
			{
				break;
			}
			Row->AddSlot().FillWidth(1.0f).Padding(3.0f, 3.0f)
			[
				MakeOptionToggle(Question->Options[OptionIndex])
			];
		}
		OptionGrid->AddSlot().AutoHeight()[ Row ];
	}

	// Title is rendered by the host header (beside the back control); this widget is the answer UI only.
	TSharedRef<SVerticalBox> Root = SNew(SVerticalBox)

		// Option grid
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
		[
			OptionGrid
		];

	// Optional free-text field.
	if (Question->bAllowFreeText)
	{
		Root->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 2.0f)
			[
				SNew(STextBlock).Text(Question->FreeTextLabel).ColorAndOpacity(SurveyWidgetStyle::TextDim)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SAssignNew(FreeTextBox, SEditableTextBox).HintText(LOCTEXT("FreeTextHint", "Optional"))
				// Cap input length for UX; the submit boundary clamps again as the hard guarantee.
				.OnTextChanged_Lambda([this](const FText& NewText)
				{
					if (FreeTextBox.IsValid() && NewText.ToString().Len() > SurveyFreeTextMaxLength)
					{
						FreeTextBox->SetText(FText::FromString(NewText.ToString().Left(SurveyFreeTextMaxLength)));
					}
				})
			]
		];
	}

	// Buttons: Next stretches to fill the row (matches the prototype). When the question is skippable,
	// Skip sits at its natural width on the left and Next fills the remaining space.
	TSharedRef<SHorizontalBox> Buttons = SNew(SHorizontalBox);
	if (!Question->bRequired)
	{
		Buttons->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
		[
			SNew(SButton)
			.Text(LOCTEXT("Skip", "Skip"))
			.OnClicked_Lambda([this]() -> FReply { EmitSkipped(); return FReply::Handled(); })
		];
	}
	Buttons->AddSlot().FillWidth(1.0f).VAlign(VAlign_Center)
	[
		SNew(SButton)
		.Text(LOCTEXT("Next", "Next"))
		.HAlign(HAlign_Center)
		.IsEnabled_Lambda([this]() { return IsSelectionValid(); })
		.OnClicked(this, &SMultiSelectQuestion::OnSubmitClicked)
	];
	Root->AddSlot().AutoHeight()[ Buttons ];

	ChildSlot[ Root ];
}

TSharedRef<SWidget> SMultiSelectQuestion::MakeOptionToggle(const FSelectOption& Option)
{
	const FString OptionId = Option.Id;
	return SNew(SCheckBox)
		.Style(&OptionToggleStyle)
		.IsChecked_Lambda([this, OptionId]()
		{
			return SelectedIds.Contains(OptionId) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
		})
		.OnCheckStateChanged_Lambda([this, OptionId](ECheckBoxState NewState)
		{
			if (NewState == ECheckBoxState::Checked)
			{
				// Single-select is mutually exclusive: a new pick replaces any prior one. The other pills'
				// bound IsChecked lambdas re-read SelectedIds, so they visually clear on the next paint.
				if (Question->bSingleSelect)
				{
					SelectedIds.Reset();
				}
				SelectedIds.AddUnique(OptionId);
			}
			else
			{
				SelectedIds.Remove(OptionId);
			}
		})
		[
			SNew(STextBlock)
			.Text(Option.Label)
			.AutoWrapText(true)
			.Justification(ETextJustify::Center)
			.ColorAndOpacity(FStyleColors::ForegroundHover)
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
		];
}

bool SMultiSelectQuestion::IsSelectionValid() const
{
	const int32 Count = SelectedIds.Num();
	if (Question->MinSelections > 0 && Count < Question->MinSelections)
	{
		return false;
	}
	if (Question->MaxSelections > 0 && Count > Question->MaxSelections)
	{
		return false;
	}
	// A required question needs at least one selection even when MinSelections is unset.
	return !Question->bRequired || Count > 0;
}

FReply SMultiSelectQuestion::OnSubmitClicked()
{
	if (!IsSelectionValid())
	{
		return FReply::Handled();
	}

	FSurveyQuestionAnswer Answer;
	Answer.QuestionId = Question->Id;
	Answer.SelectedOptionIds = SelectedIds;
	if (FreeTextBox.IsValid())
	{
		Answer.CommentText = FreeTextBox->GetText().ToString();
	}

	EmitAnswered(Answer);
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
