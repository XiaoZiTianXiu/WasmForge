// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SurveyAnswers.h"
#include "Widgets/SCompoundWidget.h"

/** Fired when the user answers (submits) a question; carries the collected answer for this question. */
DECLARE_DELEGATE_OneParam(FOnSurveyQuestionAnswered, const FSurveyQuestionAnswer& /*Answer*/);

/** Fired when the user skips a non-required question without answering. */
DECLARE_DELEGATE(FOnSurveyQuestionSkipped);

/**
 * Base for the per-question-type "template" widgets. Each concrete subclass models one question
 * type's layout and is populated from the parsed model node. The host (SNPSSurvey) instantiates the
 * matching template via FSurveyQuestionWidgetFactoryRegistry as the sequencer reaches each node, binds these
 * delegates, and swaps it into view. Because only one question shows at a time, each template only
 * has to render itself - the host and sequencer own navigation.
 */
class SSurveyQuestion : public SCompoundWidget
{
public:
	/** Host binds these after creation; they fire only on user interaction, so post-construct binding is safe. */
	FOnSurveyQuestionAnswered OnAnswered;
	FOnSurveyQuestionSkipped OnSkipped;

	/** Restore a prior answer (e.g. when the user navigates back) so the widget can reflect it. No-op by default. */
	virtual void SetInitialAnswer(const FSurveyQuestionAnswer& Answer) {}

protected:
	void EmitAnswered(const FSurveyQuestionAnswer& Answer) const { OnAnswered.ExecuteIfBound(Answer); }
	void EmitSkipped() const { OnSkipped.ExecuteIfBound(); }
};
