// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

// The client owns answer collection. Answer payloads are NOT sent to Polaris - they go through the
// client's existing analytics pipeline to Databricks (see ISurveyAnalyticsSink), carrying SurveyId
// and TrackingId so the analytics team can join with the Polaris interaction/decision events.

/** A single answered question within a survey response. */
struct FSurveyQuestionAnswer
{
	/** The answered question's stable id (FSurveyQuestion::Id). */
	FString QuestionId;

	/** NPS score, when the question was an NPSScoreQuestion. INDEX_NONE otherwise. */
	int32 Score = INDEX_NONE;

	/** Selected option ids (multi/single-select), or the chosen NPS option value as a string. */
	TArray<FString> SelectedOptionIds;

	/** Free-text comment / "tell us more" text, if provided. */
	FString CommentText;

	/** Whether the user opted in to being contacted about their feedback. */
	bool bContactOptIn = false;

	/** True if the user skipped this (non-required) question rather than answering. */
	bool bSkipped = false;
};

/** The full set of answers collected for one survey, ready to emit to analytics. */
struct FSurveyAnswers
{
	/** Survey identity (FSurvey::Id) - the Databricks join key. */
	FString SurveyId;

	/** Per-placement tracking id (FSurvey::TrackingId) - joins to Polaris events. */
	FString TrackingId;

	/** Answers in the order the questions were presented (depth-first walk order). */
	TArray<FSurveyQuestionAnswer> Answers;

	/** True if the user reached the end; false if they dismissed early (a partial response). */
	bool bComplete = false;
};
