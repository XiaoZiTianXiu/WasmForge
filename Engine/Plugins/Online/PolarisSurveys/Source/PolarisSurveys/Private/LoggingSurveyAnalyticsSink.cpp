// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ISurveyAnalyticsSink.h"

#include "SurveyAnswers.h"

DEFINE_LOG_CATEGORY_STATIC(LogSurveyAnalytics, Warning, All);

void FLoggingSurveyAnalyticsSink::RecordSurveyAnswers(const FSurveyAnswers& Answers)
{
	UE_LOGF(LogSurveyAnalytics, Log, "Survey answers | surveyId='%ls' trackingId='%ls' answerCount=%d",
		*Answers.SurveyId, *Answers.TrackingId, Answers.Answers.Num());

	for (const FSurveyQuestionAnswer& Answer : Answers.Answers)
	{
		const FString SelectedOptions = FString::Join(Answer.SelectedOptionIds, TEXT(","));
		UE_LOGF(LogSurveyAnalytics, Log,
			"  questionId='%ls' skipped=%ls score=%d options=[%ls] comment='%ls' contactOptIn=%ls",
			*Answer.QuestionId,
			Answer.bSkipped ? TEXT("true") : TEXT("false"),
			Answer.Score,
			*SelectedOptions,
			*Answer.CommentText,
			Answer.bContactOptIn ? TEXT("true") : TEXT("false"));
	}
}