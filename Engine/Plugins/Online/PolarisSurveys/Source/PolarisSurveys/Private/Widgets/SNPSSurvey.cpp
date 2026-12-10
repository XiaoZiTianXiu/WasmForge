// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SNPSSurvey.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "SurveySequencer.h"
#include "SSurveyQuestion.h"
#include "SurveyQuestionWidgetFactoryRegistry.h"
#include "SurveyScoreCurve.h"
#include "SurveyWidgetStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SNPSSurvey"

void SNPSSurvey::Construct(const FArguments& InArgs)
{
	Survey = InArgs._Survey;
	check(Survey.IsValid());

	Sequencer = MakeUnique<FSurveySequencer>(*Survey);

	ChildSlot[ BuildShell() ];

	// Show the intro screen first when the survey provides intro copy; otherwise open on the first question.
	if (!Survey->IntroTitle.IsEmpty() || !Survey->IntroBody.IsEmpty())
	{
		ShowIntro();
	}
	else
	{
		ShowCurrentQuestion();
	}
}

TSharedRef<SWidget> SNPSSurvey::BuildShell()
{
	return SNew(SBox)
		.MinDesiredWidth(360.0f)
		[
			SNew(SBorder)
			.BorderBackgroundColor(SurveyWidgetStyle::DarkBg)
			.Padding(FMargin(14.0f))
			[
				SNew(SVerticalBox)

				// Header: back control (left), step text, close (X) on the right.
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)
				[
					SNew(SHorizontalBox)

					// Back control: bubble/chip with "N of M" beneath it; both swap to "< / Back" on hover.
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SAssignNew(BackButton, SButton)
						.ButtonStyle(FCoreStyle::Get(), "NoBorder")
						.ContentPadding(FMargin(0.0f))
						.Visibility(this, &SNPSSurvey::GetBackControlVisibility)
						.OnClicked(this, &SNPSSurvey::HandleBackClicked)
						[
							SNew(SOverlay)

							// Normal: contextual icon + "N of M" below it. Hidden on hover (when back is active).
							+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
							[
								SNew(SVerticalBox)
								.Visibility(this, &SNPSSurvey::GetBackIconVisibility)
								+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
								[
									SAssignNew(BackIconHost, SBox).WidthOverride(30.0f).HeightOverride(30.0f)
								]
								+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 2.0f, 0.0f, 0.0f)
								[
									SNew(STextBlock).Text(this, &SNPSSurvey::GetStepText)
									.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8)).ColorAndOpacity(SurveyWidgetStyle::TextDim)
								]
							]

							// Back affordance: left arrow over "Back". Shown on hover (when back is active).
							+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
							[
								SNew(SVerticalBox)
								.Visibility(this, &SNPSSurvey::GetBackLabelVisibility)
								+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
								[
									SNew(STextBlock).Text(FText::FromString(TEXT("\u25C0"))) // U+25C0 BLACK LEFT-POINTING TRIANGLE
									.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9)).ColorAndOpacity(SurveyWidgetStyle::TextWhite)
								]
								+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
								[
									SNew(STextBlock).Text(LOCTEXT("Back", "Back"))
									.Font(FCoreStyle::GetDefaultFontStyle("Regular", 7)).ColorAndOpacity(SurveyWidgetStyle::TextWhite)
								]
							]
						]
					]

					// Question title (bold) + optional subtitle (dim, not bold) stacked, to the right of the
					// back control and vertically centered within the same header block as the icon + "N of M".
					+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(FMargin(10.0f, 0.0f, 8.0f, 0.0f))
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(STextBlock)
							.Text(this, &SNPSSurvey::GetQuestionTitle)
							.AutoWrapText(true)
							.ColorAndOpacity(SurveyWidgetStyle::TextWhite)
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
						]
						// Subtitle: a line of space above it, dim and not bold; collapses when absent.
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f, 0.0f, 0.0f)
						[
							SNew(STextBlock)
							.Text(this, &SNPSSurvey::GetQuestionSubtitle)
							.Visibility(this, &SNPSSurvey::GetSubtitleVisibility)
							.AutoWrapText(true)
							.ColorAndOpacity(SurveyWidgetStyle::TextDim)
							.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
						]
					]

					// Close (X)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top)
					[
						SNew(SButton)
						.ButtonStyle(FCoreStyle::Get(), "NoBorder")
						.ContentPadding(FMargin(2.0f))
						.OnClicked(this, &SNPSSurvey::HandleDismissClicked)
						[
							SNew(STextBlock)
							.Text(FText::FromString(TEXT("\u2715"))) // U+2715 MULTIPLICATION X
							.ColorAndOpacity(SurveyWidgetStyle::TextDim)
							.Font(FCoreStyle::GetDefaultFontStyle("Regular", 11))
						]
					]
				]

				// Swappable content area: current question / thank-you.
				+ SVerticalBox::Slot().AutoHeight()
				[
					SAssignNew(ContentHost, SBox)
				]
			]
		];
}

bool SNPSSurvey::CanGoBack() const
{
	return Sequencer.IsValid() && Sequencer->CanGoBack() && !bCompleted;
}

EVisibility SNPSSurvey::GetBackControlVisibility() const
{
	// No back control (icon, step text, or bubble) on the intro screen, the thank-you screen, or once complete.
	const bool bHasQuestion = Sequencer.IsValid() && Sequencer->GetCurrentQuestion() != nullptr;
	return (bHasQuestion && !bCompleted && !bShowingIntro) ? EVisibility::Visible : EVisibility::Collapsed;
}

bool SNPSSurvey::IsBackHovered() const
{
	return BackButton.IsValid() && BackButton->IsHovered();
}

EVisibility SNPSSurvey::GetBackIconVisibility() const
{
	// Hidden (not Collapsed) so the hidden state still reserves space - the control keeps a stable
	// size across the hover swap, otherwise it resizes, the cursor leaves it, and it flickers.
	return (IsBackHovered() && CanGoBack()) ? EVisibility::Hidden : EVisibility::Visible;
}

EVisibility SNPSSurvey::GetBackLabelVisibility() const
{
	return (IsBackHovered() && CanGoBack()) ? EVisibility::Visible : EVisibility::Hidden;
}

FText SNPSSurvey::GetStepText() const
{
	if (!Sequencer.IsValid() || Sequencer->IsComplete() || bShowingIntro)
	{
		return FText::GetEmpty();
	}
	return FText::Format(LOCTEXT("StepFmt", "{0} of {1}"),
		FText::AsNumber(Sequencer->GetCurrentStepNumber()), FText::AsNumber(Sequencer->GetTotalSteps()));
}

FText SNPSSurvey::GetQuestionTitle() const
{
	// The host owns the title (in the header row beside the back control); question widgets render
	// only their answer UI. Empty on the intro/thank-you screens, which draw their own copy.
	if (bShowingIntro || !Sequencer.IsValid())
	{
		return FText::GetEmpty();
	}
	const FSurveyQuestion* Current = Sequencer->GetCurrentQuestion();
	return Current ? Current->Title : FText::GetEmpty();
}

FText SNPSSurvey::GetQuestionSubtitle() const
{
	// Subtitle is optional and shares the title's guards (empty on intro/thank-you screens).
	if (bShowingIntro || !Sequencer.IsValid())
	{
		return FText::GetEmpty();
	}
	const FSurveyQuestion* Current = Sequencer->GetCurrentQuestion();
	return Current ? Current->Subtitle : FText::GetEmpty();
}

EVisibility SNPSSurvey::GetSubtitleVisibility() const
{
	// Collapse (not just blank) when there's no subtitle so the spacer above it doesn't leave a gap.
	return GetQuestionSubtitle().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
}

TSharedRef<SWidget> SNPSSurvey::MakeBackIcon()
{
	// Sequencer may be invalid here (every other method in this class guards it); when it is, there's no
	// score context to mirror, so fall through to the default bubble below.
	if (Sequencer.IsValid())
	{
		const FSurveyBackContext& Context = Sequencer->GetCurrentContext();
		if (Context.bFromScore)
		{
			// Chip mirroring the score the user picked: a filled rounded box in the score's curve color
			// (a tinted "Border" outline leaves the center dark) with just the emoji - no score number.
			const int32 Curve = SurveyScoreCurve::IndexForPosition(Context.ScoreOptionIndex, Context.ScoreOptionCount);
			ChipBrush = MakeShared<FSlateRoundedBoxBrush>(SurveyScoreCurve::Color(Curve), 5.0f);
			return SNew(SBorder)
				.BorderImage(ChipBrush.Get())
				.HAlign(HAlign_Center).VAlign(VAlign_Center)
				[
					SNew(STextBlock).Text(SurveyScoreCurve::Emoji(Curve)).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
				];
		}
	}

	// Default: blue speech-bubble "?" icon. The engine comment-bubble brush provides the bubble + tail;
	// we tint it with the periwinkle blue. The "?" is the panel's dark color so it reads as a cut-out.
	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("Graph.Node.CommentBubble"))
		.BorderBackgroundColor(SurveyWidgetStyle::IconBlue)
		.HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(STextBlock).Text(FText::FromString(TEXT("?"))).ColorAndOpacity(SurveyWidgetStyle::DarkBg)
		];
}

void SNPSSurvey::RefreshBackControl()
{
	if (BackIconHost.IsValid())
	{
		BackIconHost->SetContent(MakeBackIcon());
	}
}

void SNPSSurvey::ShowIntro()
{
	bShowingIntro = true;
	if (!ContentHost.IsValid())
	{
		return;
	}

	ContentHost->SetContent(
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)
		[
			SNew(STextBlock).Text(Survey->IntroTitle).AutoWrapText(true)
			.ColorAndOpacity(SurveyWidgetStyle::TextWhite).Font(FAppStyle::GetFontStyle("TinyText"))
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)
		[
			SNew(STextBlock).Text(Survey->IntroBody).AutoWrapText(true)
			.ColorAndOpacity(SurveyWidgetStyle::TextDim).Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
		[
			SNew(SButton)
			.Text(LOCTEXT("Begin", "Begin"))
			.OnClicked_Lambda([this]() -> FReply { ShowCurrentQuestion(); return FReply::Handled(); })
		]
	);
}

void SNPSSurvey::ShowCurrentQuestion()
{
	bShowingIntro = false;
	if (!ContentHost.IsValid() || !Sequencer.IsValid())
	{
		return;
	}

	// Walk forward, skipping any question whose type has no registered template (unsupported/future types).
	while (TSharedPtr<FSurveyQuestion> Current = Sequencer->GetCurrentQuestionShared())
	{
		TSharedPtr<SSurveyQuestion> QuestionWidget = FSurveyQuestionWidgetFactoryRegistry::Get().Create(Current.ToSharedRef());
		if (!QuestionWidget.IsValid())
		{
			Sequencer->Skip();
			continue;
		}

		QuestionWidget->OnAnswered.BindSP(this, &SNPSSurvey::HandleAnswered);
		QuestionWidget->OnSkipped.BindSP(this, &SNPSSurvey::HandleSkipped);

		// Restore the prior selection (highlight) when the user has navigated back to this question.
		if (const FSurveyQuestionAnswer* Prior = Sequencer->GetLastAnswerForCurrent())
		{
			QuestionWidget->SetInitialAnswer(*Prior);
		}

		ContentHost->SetContent(QuestionWidget.ToSharedRef());
		RefreshBackControl();
		return;
	}

	// No more questions -> thank-you.
	ShowThankYou();
}

void SNPSSurvey::ShowThankYou()
{
	bCompleted = true;
	RefreshBackControl();

	// Hand the collected answers to the host for the answered-event + analytics emission.
	if (Sequencer.IsValid())
	{
		OnCompleted.ExecuteIfBound(Sequencer->GetAnswers());
	}

	// With no thank-you copy there's nothing to show - treat the survey as done and close immediately
	// rather than presenting an empty thank-you panel with a lone Close button.
	const bool bHasThankYou = Survey.IsValid() && (!Survey->ThankYouTitle.IsEmpty() || !Survey->ThankYouBody.IsEmpty());
	if (!bHasThankYou)
	{
		OnRequestClose.ExecuteIfBound();
		return;
	}

	if (ContentHost.IsValid())
	{
		ContentHost->SetContent(
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SNew(STextBlock).Text(Survey->ThankYouTitle).AutoWrapText(true)
				.ColorAndOpacity(SurveyWidgetStyle::TextWhite).Font(FAppStyle::GetFontStyle("TinyText"))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)
			[
				SNew(STextBlock).Text(Survey->ThankYouBody).AutoWrapText(true)
				.ColorAndOpacity(SurveyWidgetStyle::TextDim).Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
			[
				SNew(SButton)
				.Text(LOCTEXT("Close", "Close"))
				.OnClicked_Lambda([this]() -> FReply { OnRequestClose.ExecuteIfBound(); return FReply::Handled(); })
			]
		);
	}
}

void SNPSSurvey::HandleAnswered(const FSurveyQuestionAnswer& Answer)
{
	if (Sequencer.IsValid())
	{
		Sequencer->SubmitAnswer(Answer);
	}
	ShowCurrentQuestion();
}

void SNPSSurvey::HandleSkipped()
{
	if (Sequencer.IsValid())
	{
		Sequencer->Skip();
	}
	ShowCurrentQuestion();
}

FReply SNPSSurvey::HandleBackClicked()
{
	if (Sequencer.IsValid() && Sequencer->CanGoBack())
	{
		Sequencer->GoBack();
		ShowCurrentQuestion();
	}
	return FReply::Handled();
}

FReply SNPSSurvey::HandleDismissClicked()
{
	// Dismissing before completion sends any partial answers (no answered event); the manager decides
	// whether there's anything worth recording.
	if (!bCompleted && Sequencer.IsValid())
	{
		OnDismissed.ExecuteIfBound(Sequencer->GetAnswers());
	}
	OnRequestClose.ExecuteIfBound();
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
