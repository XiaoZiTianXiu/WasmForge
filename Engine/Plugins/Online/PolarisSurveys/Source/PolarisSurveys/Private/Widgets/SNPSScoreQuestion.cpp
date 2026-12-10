// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SNPSScoreQuestion.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Styling/StyleColors.h"
#include "SurveyTextSanitizer.h"
#include "SurveyScoreCurve.h"
#include "SurveyWidgetStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SNPSScoreQuestion"

namespace UE::Survey::SNPSScoreQuestionHelpers::Private
{
	constexpr float ScoreButtonSize = 24.0f; // The colored, clickable button (compact, adjacent).
	constexpr float ScoreButtonRadius = 5.0f;
	constexpr float ScoreButtonOutlineWidth = 1.0f;
	// The selection ring is drawn at the button size but render-transform-scaled outward, so it does
	// NOT reserve layout space (only one button is selected at a time). Scale chosen for ~2px gap +
	// ~2px visual outline: (24*S - 24)/2 = gap + outline*S. Base outline 1.5 x scale ~= 2px visual.
	constexpr float ScoreRingScale = 1.34f;
	constexpr float ScoreRingBaseWidth = 1.5f;
	constexpr float ScoreRingRadius = 5.0f;
}

TSharedRef<SSurveyQuestion> SNPSScoreQuestion::Create(const TSharedRef<FSurveyQuestion>& InQuestion)
{
	TSharedRef<FNPSScoreQuestion> Typed = StaticCastSharedRef<FNPSScoreQuestion>(InQuestion);
	return SNew(SNPSScoreQuestion).Question(Typed);
}

void SNPSScoreQuestion::SetInitialAnswer(const FSurveyQuestionAnswer& Answer)
{
	SelectedValue = Answer.Score; // the selection-ring SImage's Visibility_Lambda reads this on the next paint
}

void SNPSScoreQuestion::Construct(const FArguments& InArgs)
{
	using namespace UE::Survey::SNPSScoreQuestionHelpers::Private;

	Question = InArgs._Question;
	check(Question.IsValid());

	// Shared overlays: translucent-white hover highlight, and the white selection ring (transparent fill).
	HoverHighlightBrush = MakeShared<FSlateRoundedBoxBrush>(FLinearColor(1.0f, 1.0f, 1.0f, 0.20f), ScoreButtonRadius);
	SelectionRingBrush = MakeShared<FSlateRoundedBoxBrush>(FLinearColor::Transparent, ScoreRingRadius, FStyleColors::White, ScoreRingBaseWidth);

	// --- Score buttons, contiguous and in order (one per parsed option). ---
	const int32 NumOptions = Question->Options.Num();
	ScoreButtons.Reset();
	TSharedRef<SHorizontalBox> ScoreRow = SNew(SHorizontalBox);
	for (int32 Index = 0; Index < NumOptions; ++Index)
	{
		ScoreRow->AddSlot().AutoWidth().Padding(2.0f, 0.0f)
		[
			MakeScoreButton(Question->Options[Index], SurveyScoreCurve::IndexForPosition(Index, NumOptions))
		];
	}

	// Endpoint labels are shown as text; intermediate labels appear as button tooltips (see MakeScoreButton).
	const FText LeftLabel = NumOptions > 0 ? Question->Options[0].Label : FText::GetEmpty();
	const FText RightLabel = NumOptions > 0 ? Question->Options.Last().Label : FText::GetEmpty();

	// Buttons + endpoint scale grouped so the scale row stretches to exactly the button-row width:
	// the left/right labels line up under the first/last buttons and the arrow runs between them.
	TSharedRef<SVerticalBox> Scale = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 0.0f, 0.0f, 4.0f)
		[
			ScoreRow
		]
		// "Not at all" -------> "Extremely". Line + arrowhead both vertically centered so they align.
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(STextBlock).Text(LeftLabel)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 7)).ColorAndOpacity(SurveyWidgetStyle::TextDim)
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(FMargin(6.0f, 0.0f, 4.0f, 0.0f))
			[
				// Line spans the full width; the arrowhead overlays its right end so they read as one arrow.
				SNew(SOverlay)
				+ SOverlay::Slot().VAlign(VAlign_Center)
				[
					SNew(SBox).HeightOverride(2.0f)
					[
						SNew(SImage).Image(FAppStyle::GetBrush("WhiteBrush")).ColorAndOpacity(FLinearColor::White)
					]
				]
				+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Center)
				[
					SNew(SBox).WidthOverride(10.0f).HeightOverride(10.0f)
					[
						SNew(SImage).Image(FAppStyle::GetBrush("Icons.ArrowRight")).ColorAndOpacity(FLinearColor::White)
					]
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(STextBlock).Text(RightLabel)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 7)).ColorAndOpacity(SurveyWidgetStyle::TextDim)
			]
		];

	// Title is rendered by the host header (beside the back control); this widget is the answer UI only.
	TSharedRef<SVerticalBox> Root = SNew(SVerticalBox)

		// Centered score scale (equal flexible margins on both sides). Clicking a score submits
		// immediately (no separate button) - the user can return via the back control to revise.
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f)[ SNullWidget::NullWidget ]
			+ SHorizontalBox::Slot().AutoWidth()[ Scale ]
			+ SHorizontalBox::Slot().FillWidth(1.0f)[ SNullWidget::NullWidget ]
		];

	// Optional comment field.
	if (Question->bAllowComment)
	{
		Root->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 2.0f)
			[
				SNew(STextBlock).Text(Question->CommentPrompt).ColorAndOpacity(SurveyWidgetStyle::TextDim)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SAssignNew(CommentBox, SEditableTextBox)
				.HintText(LOCTEXT("CommentHint", "Optional"))
				// Cap input length for UX; the submit boundary clamps again as the hard guarantee.
				.OnTextChanged_Lambda([this](const FText& NewText)
				{
					if (CommentBox.IsValid() && NewText.ToString().Len() > SurveyFreeTextMaxLength)
					{
						CommentBox->SetText(FText::FromString(NewText.ToString().Left(SurveyFreeTextMaxLength)));
					}
				})
			]
		];
	}

	// Optional contact opt-in checkbox.
	if (Question->bAllowContactOptIn)
	{
		Root->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
		[
			SNew(SCheckBox)
			.OnCheckStateChanged_Lambda([this](ECheckBoxState State){ bContactOptIn = (State == ECheckBoxState::Checked); })
			[
				SNew(STextBlock).Text(Question->ContactOptInLabel).ColorAndOpacity(SurveyWidgetStyle::TextDim)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
			]
		];
	}

	ChildSlot[ Root ];
}

TSharedRef<SWidget> SNPSScoreQuestion::MakeScoreButton(const FNPSScoreOption& Option, int32 CurveIndex)
{
	using namespace UE::Survey::SNPSScoreQuestionHelpers::Private;

	const int32 Value = Option.Value;
	const int32 Index = ScoreButtons.Num();
	const FLinearColor Color = SurveyScoreCurve::Color(CurveIndex);
	const FText EmojiText = SurveyScoreCurve::Emoji(CurveIndex);

	// Rounded box: gradient fill with a thin black outline. (Selection is a separate ring around it.)
	TSharedRef<FSlateBrush> FillBrush = MakeShared<FSlateRoundedBoxBrush>(Color, ScoreButtonRadius, FStyleColors::Black, ScoreButtonOutlineWidth);
	OwnedBrushes.Add(FillBrush);
	const FSlateBrush* FillPtr = &FillBrush.Get();      // TSharedRef::Get() -> reference
	const FSlateBrush* HoverPtr = HoverHighlightBrush.Get(); // TSharedPtr::Get() -> pointer
	const FSlateBrush* RingPtr = SelectionRingBrush.Get();   // TSharedPtr::Get() -> pointer

	TSharedPtr<SButton> Button;
	TSharedRef<SWidget> Item = SNew(SVerticalBox)

		// Number ABOVE the button (matches the prototype).
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 0.0f, 0.0f, 1.0f)
		[
			SNew(STextBlock).Text(FText::AsNumber(Value))
			.Font(FCoreStyle::GetDefaultFontStyle("Bold", 7)).ColorAndOpacity(SurveyWidgetStyle::TextDim)
		]

		// Compact button (drives layout) with a hover grow; the selection ring is a sibling that is
		// render-transform-scaled outward, so it shows a ~2px gap WITHOUT reserving layout space
		// (only one button is selected, so overlapping a neighbor's gap is fine). The ring scales with
		// the button on hover (shared parent transform), so the gap holds when hovered.
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
		[
			SNew(SBox).WidthOverride(ScoreButtonSize).HeightOverride(ScoreButtonSize)
			.RenderTransformPivot(FVector2D(0.5f, 0.5f))
			.RenderTransform(TAttribute<TOptional<FSlateRenderTransform>>::CreateLambda([this, Index]() -> TOptional<FSlateRenderTransform>
			{
				return FSlateRenderTransform(FScale2D(IsScoreHovered(Index) ? 1.15f : 1.0f));
			}))
			[
				SNew(SOverlay)

				// The clickable button: rounded fill + black outline, hover highlight, emoji.
				+ SOverlay::Slot()
				[
					SAssignNew(Button, SButton)
					.ButtonStyle(FCoreStyle::Get(), "NoBorder")
					.ContentPadding(FMargin(0.0f))
					.ToolTipText(Option.Label) // intermediate labels show on hover; endpoints also shown as text
					.OnClicked_Lambda([this, Value]() -> FReply { return OnScoreClicked(Value); })
					[
						SNew(SOverlay)
						+ SOverlay::Slot()
						[
							SNew(SImage).Image(FillPtr)
						]
						+ SOverlay::Slot()
						[
							SNew(SImage).Image(HoverPtr)
							.Visibility_Lambda([this, Index]()
							{
								return IsScoreHovered(Index) ? EVisibility::HitTestInvisible : EVisibility::Hidden;
							})
						]
						+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
						[
							SNew(STextBlock).Text(EmojiText)
							.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
						]
					]
				]

				// Selection ring, scaled outward (no layout footprint), shown only when selected.
				+ SOverlay::Slot()
				[
					SNew(SImage).Image(RingPtr)
					.RenderTransformPivot(FVector2D(0.5f, 0.5f))
					.RenderTransform(TOptional<FSlateRenderTransform>(FSlateRenderTransform(FScale2D(ScoreRingScale))))
					.Visibility_Lambda([this, Value]()
					{
						return SelectedValue == Value ? EVisibility::HitTestInvisible : EVisibility::Hidden;
					})
				]
			]
		];

	ScoreButtons.Add(Button);
	return Item;
}

bool SNPSScoreQuestion::IsScoreHovered(int32 Index) const
{
	return ScoreButtons.IsValidIndex(Index) && ScoreButtons[Index].IsValid() && ScoreButtons[Index]->IsHovered();
}

FReply SNPSScoreQuestion::OnScoreClicked(int32 Value)
{
	// Clicking a score is the submit action - capture the score plus any comment / opt-in and advance.
	SelectedValue = Value;

	FSurveyQuestionAnswer Answer;
	Answer.QuestionId = Question->Id;
	Answer.Score = Value;
	Answer.SelectedOptionIds.Add(FString::FromInt(Value));
	if (CommentBox.IsValid())
	{
		Answer.CommentText = CommentBox->GetText().ToString();
	}
	Answer.bContactOptIn = bContactOptIn;

	EmitAnswered(Answer);
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
