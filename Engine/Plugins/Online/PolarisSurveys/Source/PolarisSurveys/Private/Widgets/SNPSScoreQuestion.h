// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SurveyModel.h"
#include "SSurveyQuestion.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

struct FSlateBrush;
class SButton;
class SEditableTextBox;

/**
 * Template widget for an NPSScoreQuestion: a row of score buttons built from the parsed options
 * (0-10 standard, or fewer for shorter scales), with optional endpoint labels, an optional free-text
 * comment field, and an optional contact opt-in checkbox. Emits an answer carrying the chosen score
 * (which drives branching), the comment, and the opt-in.
 */
class SNPSScoreQuestion : public SSurveyQuestion
{
public:
	SLATE_BEGIN_ARGS(SNPSScoreQuestion) {}
		SLATE_ARGUMENT(TSharedPtr<FNPSScoreQuestion>, Question)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Registry factory: build the widget for a model node. */
	static TSharedRef<SSurveyQuestion> Create(const TSharedRef<FSurveyQuestion>& Question);

	/** Pre-select a score (used when the user navigates back to this question) so it's highlighted. */
	virtual void SetInitialAnswer(const FSurveyQuestionAnswer& Answer) override;

private:
	TSharedRef<SWidget> MakeScoreButton(const FNPSScoreOption& Option, int32 CurveIndex);
	FReply OnScoreClicked(int32 Value);

	/** Whether the score button at the given row index is currently hovered (drives grow + highlight). */
	bool IsScoreHovered(int32 Index) const;

	TSharedPtr<FNPSScoreQuestion> Question;
	TSharedPtr<SEditableTextBox> CommentBox;
	bool bContactOptIn = false;

	/** Currently/previously selected score (INDEX_NONE = none). Drives the selection highlight only;
	 *  clicking a score advances immediately. */
	int32 SelectedValue = INDEX_NONE;

	/** Per-button rounded-box brushes (fill/outline), kept alive for the widget's lifetime. */
	TArray<TSharedPtr<FSlateBrush>> OwnedBrushes;

	/** Translucent white rounded-box overlay shown across a button on hover. */
	TSharedPtr<FSlateBrush> HoverHighlightBrush;

	/** White rounded outline drawn around the selected button (with a gap); transparent fill. */
	TSharedPtr<FSlateBrush> SelectionRingBrush;

	/** Score buttons by row index, for per-button hover queries. */
	TArray<TSharedPtr<SButton>> ScoreButtons;
};
