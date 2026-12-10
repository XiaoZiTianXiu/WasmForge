// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateTypes.h"
#include "SurveyModel.h"
#include "SSurveyQuestion.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

class SEditableTextBox;

/**
 * Template widget for a MultiSelectQuestion: a grid of toggle options built from the parsed options,
 * honoring min/max selection counts, with an optional free-text field. Emits an answer carrying the
 * selected option ids (which drive branching) and the free text.
 *
 * Also serves SingleSelectQuestion: when the model's bSingleSelect is set the same pills run in a
 * mutually-exclusive mode (a new pick replaces the prior one), advancing via the same Next button.
 */
class SMultiSelectQuestion : public SSurveyQuestion
{
public:
	SLATE_BEGIN_ARGS(SMultiSelectQuestion) {}
		SLATE_ARGUMENT(TSharedPtr<FMultiSelectQuestion>, Question)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Registry factory: build the widget for a model node. */
	static TSharedRef<SSurveyQuestion> Create(const TSharedRef<FSurveyQuestion>& Question);

	/** Restore prior selections + free text (when the user navigates back to this question). */
	virtual void SetInitialAnswer(const FSurveyQuestionAnswer& Answer) override;

private:
	TSharedRef<SWidget> MakeOptionToggle(const FSelectOption& Option);
	bool IsSelectionValid() const;
	FReply OnSubmitClicked();

	TSharedPtr<FMultiSelectQuestion> Question;
	TSharedPtr<SEditableTextBox> FreeTextBox;
	TArray<FString> SelectedIds;

	/** Rounded toggle-button style (per state incl. hover) shared by all option pills. */
	FCheckBoxStyle OptionToggleStyle;
};
