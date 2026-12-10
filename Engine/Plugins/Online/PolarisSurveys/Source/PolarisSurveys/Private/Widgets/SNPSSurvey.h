// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SurveyAnswers.h"
#include "SurveyModel.h"
#include "SurveySequencer.h" // complete type required: TUniquePtr<FSurveySequencer> member destroyed via shared-ref refcount in other TUs
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/Notifications/INotificationWidget.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SCompoundWidget.h"

struct FSlateBrush;
class SBox;
class SButton;
class SSurveyQuestion;

/** Fired once when the user submits the final question; carries the full collected answer set. */
DECLARE_DELEGATE_OneParam(FOnSurveyCompleted, const FSurveyAnswers& /*Answers*/);

/** Fired when the user dismisses before completing; carries whatever partial answers were collected. */
DECLARE_DELEGATE_OneParam(FOnSurveyDismissed, const FSurveyAnswers& /*PartialAnswers*/);

/**
 * Survey host / shell - the portable core. Owns the FSurveySequencer and renders the survey one
 * question at a time: question templates (via the registry) -> thank-you. A top-left back control
 * (default question bubble, or the chosen score's chip for a score follow-up) steps back; on hover it
 * shows "Back" with a left arrow, and the "N of M" step text shares the back-click region. The control
 * is inert on the first question. Surface-agnostic: toast ContentWidget (INotificationWidget) or SWindow.
 */
class SNPSSurvey : public SCompoundWidget, public INotificationWidget
{
public:
	SLATE_BEGIN_ARGS(SNPSSurvey) {}
		SLATE_ARGUMENT(TSharedPtr<FSurvey>, Survey)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	// Host wires these after creation. Surface-agnostic: the manager binds them to the toast/window.
	/** The user completed the survey; payload is ready for analytics. */
	FOnSurveyCompleted OnCompleted;
	/** The user dismissed before completing; carries any partial answers (no answered event). */
	FOnSurveyDismissed OnDismissed;
	/** Ask the host surface (toast/window) to close. */
	FSimpleDelegate OnRequestClose;

	//~ INotificationWidget
	virtual void OnSetCompletionState(SNotificationItem::ECompletionState) override {}
	virtual TSharedRef<SWidget> AsWidget() override { return AsShared(); }

private:
	TSharedRef<SWidget> BuildShell();
	void ShowIntro();
	void ShowCurrentQuestion();
	void ShowThankYou();
	void RefreshBackControl();

	void HandleAnswered(const FSurveyQuestionAnswer& Answer);
	void HandleSkipped();
	FReply HandleDismissClicked();
	FReply HandleBackClicked();

	// Back-control state helpers (bound into the header so they update as the walk advances).
	// Non-const: rebuilds the per-score ChipBrush below.
	TSharedRef<SWidget> MakeBackIcon();
	bool CanGoBack() const;
	bool IsBackHovered() const;
	EVisibility GetBackControlVisibility() const;
	EVisibility GetBackIconVisibility() const;
	EVisibility GetBackLabelVisibility() const;
	FText GetStepText() const;
	FText GetQuestionTitle() const;
	FText GetQuestionSubtitle() const;
	EVisibility GetSubtitleVisibility() const;

	TSharedPtr<FSurvey> Survey;
	TUniquePtr<FSurveySequencer> Sequencer;
	TSharedPtr<SBox> ContentHost;
	TSharedPtr<SButton> BackButton;
	TSharedPtr<SBox> BackIconHost;
	/** Filled rounded-box brush for the score back-chip, recolored per shown score in MakeBackIcon. */
	TSharedPtr<FSlateBrush> ChipBrush;
	bool bCompleted = false;
	bool bShowingIntro = false;
};
